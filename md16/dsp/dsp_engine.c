/**
 * @file dsp_engine.c
 * @brief Core 1 real-time block processor (44.1 kHz, 64-sample blocks, zero malloc).
 *
 * Implements:
 *  - Lock-free SPSC queue draining with memory barriers & core1_shadow_ack
 *  - 12-voice deterministic voice stealer & 4 choke groups (2 ms anti-click fade)
 *  - 16 cross-routable block-rate (689 Hz) LFOs (FREE / TRIG / HOLD, 6 shapes)
 *  - Fractional Parameter Slide (float accumulator, zero quantization stall)
 *  - Per-step ratchet retriggers (RTRG) & live Control-All delta updates
 */
#include "dsp_engine.h"
#include "dsp_math.h"
#include <string.h>

MD16_AT_RAM static void sync_kit_to_dsp(DspEngine *eng, const Kit *k) {
    eng->active_kit  = k;
    eng->master_live = k->master;
    for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
        const TrackConfig *tc = &k->tracks[t];
        TrackDSP *v = &eng->voices[t];
        v->machine_id    = tc->machine_id;
        v->vol           = tc->vol;
        v->pan           = tc->pan;
        v->fltw          = tc->fltw;
        v->am_depth_freq = tc->am_depth_freq;
        v->eq_freq_gain  = tc->eq_freq_gain;
        v->send_split    = tc->send_split;
        for (uint8_t p = 0; p < 8U; ++p) v->base_params[p] = tc->params[p];
        v->pitch_f      = (float)tc->params[0];
        v->pitch_target = (float)tc->params[0];
        /* Sync LFO config */
        LfoState *lfo = &eng->lfos[t];
        lfo->target_track = (tc->lfo_dest >> 4) & 0x0FU;
        lfo->target_param = tc->lfo_dest & 0x0FU;
        if (lfo->target_param >= 12U) lfo->target_param = 0U;
        lfo->speed = tc->lfo_speed & 0x7FU;
        lfo->depth = tc->lfo_depth;
        lfo->shape = (tc->lfo_shape_mode >> 4) & 0x07U;
        lfo->mode  = tc->lfo_shape_mode & 0x03U;
    }
}

void dsp_engine_init(DspEngine *eng, KitManager *km, TriggerSPSC *tq, ParamSPSC *pq) {
    memset(eng, 0, sizeof(*eng));
    eng->kit_mgr = km;
    eng->trig_q  = tq;
    eng->param_q = pq;
    eng->bpm     = 132.0f;
    dsp_machines_init(&eng->shared);
    dsp_fx_init(&eng->mfx);
    for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
        eng->voices[t].ks_slot   = 0xFFU;
        eng->voices[t].rng_state = 0x13579BDFU ^ ((uint32_t)t * 0x9E3779B9U);
        eng->lfos[t].rng         = 0x2468ACE1U ^ ((uint32_t)t * 0x85EBCA6BU);
    }
    for (uint8_t p = 0; p < MD16_POLY_VOICES; ++p) {
        eng->poly_voices[p].ks_slot   = 0xFFU;
        eng->poly_voices[p].rng_state = 0x517CC1B7U ^ ((uint32_t)p * 0x9E3779B9U);
    }
    if (km) {
        sync_kit_to_dsp(eng, &km->kit_audio_shadow[km->active_shadow_idx]);
        km->core1_shadow_ack = km->active_shadow_idx;
    }
}

bool dsp_spsc_push_trig(TriggerSPSC *q, const TriggerEvent *ev) {
    fm1_hal_dcache_invalidate((void *)&q->tail, sizeof(q->tail));
    uint32_t h = q->head;
    uint32_t next = (h + 1U) & 63U;
    if (next == q->tail) return false;
    MD16_MEM_BARRIER();
    q->buf[h] = *ev;
    MD16_MEM_BARRIER();
    fm1_hal_dcache_clean(&q->buf[h], sizeof(TriggerEvent));
    MD16_MEM_BARRIER();
    q->head = next;
    fm1_hal_dcache_clean((const void *)&q->head, sizeof(q->head));
    return true;
}

bool dsp_spsc_push_cmd(ParamSPSC *q, const ParamCmd *cmd) {
    fm1_hal_dcache_invalidate((void *)&q->tail, sizeof(q->tail));
    uint32_t h = q->head;
    uint32_t next = (h + 1U) & 31U;
    if (next == q->tail) return false;
    MD16_MEM_BARRIER();
    q->buf[h] = *cmd;
    MD16_MEM_BARRIER();
    fm1_hal_dcache_clean(&q->buf[h], sizeof(ParamCmd));
    MD16_MEM_BARRIER();
    q->head = next;
    fm1_hal_dcache_clean((const void *)&q->head, sizeof(q->head));
    return true;
}

MD16_AT_RAM static void enforce_voice_cap(DspEngine *eng, uint8_t incoming_trk) {
    uint8_t active_cnt = 0U;
    for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
        if (t != incoming_trk && eng->voices[t].active == 1U) active_cnt++;
    }
    if (active_cnt < MD16_MAX_ACTIVE_VOICE) return;

    /* Deterministic stealer: lowest envelope non-BD voice (prefer M1-M4 / CH / RC) */
    uint8_t victim = 0xFFU;
    float lowest_score = 1e9f;
    for (uint8_t t = 1; t < MD16_NUM_TRACKS; ++t) {
        if (t == incoming_trk || eng->voices[t].active != 1U) continue;
        float bias = (t >= 12U || t == 8U || t == 10U) ? 0.5f : 1.0f;
        float score = eng->voices[t].amp_env * bias;
        if (score < lowest_score) {
            lowest_score = score;
            victim = t;
        }
    }
    if (victim != 0xFFU) {
        eng->voices[victim].active     = 2U; /* 2 ms anti-click choke fade */
        eng->voices[victim].retrig_rem = 0U;
    }
}

MD16_AT_RAM static void apply_choke_group(DspEngine *eng, uint8_t trk) {
    if (!eng->active_kit) return;
    uint8_t grp = (eng->active_kit->tracks[trk].flags >> 1) & 0x07U;
    if (grp == 0U) return;
    for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
        if (t == trk || eng->voices[t].active != 1U) continue;
        uint8_t tgrp = (eng->active_kit->tracks[t].flags >> 1) & 0x07U;
        if (tgrp == grp) {
            eng->voices[t].active     = 2U;
            eng->voices[t].retrig_rem = 0U;
        }
    }
}

MD16_AT_RAM static void fire_owner_lfo(LfoState *lfo) {
    if (lfo->mode == 1U) { /* TRIG: reset phase */
        lfo->phase = 0.0f;
    } else if (lfo->mode == 2U) { /* HOLD: latch current output */
        lfo->sh_val = lfo->last_out;
    }
}

MD16_AT_RAM static void handle_trigger_event(DspEngine *eng, const TriggerEvent *ev) {
    if (ev->type == EVT_RELOAD_KIT) {
        if (eng->kit_mgr) {
            uint8_t idx = ev->track & 1U;
            fm1_hal_dcache_invalidate(&eng->kit_mgr->kit_audio_shadow[idx], sizeof(Kit));
            sync_kit_to_dsp(eng, &eng->kit_mgr->kit_audio_shadow[idx]);
            MD16_MEM_BARRIER();
            eng->kit_mgr->core1_shadow_ack = idx;
            MD16_MEM_BARRIER();
            fm1_hal_dcache_clean((const void *)&eng->kit_mgr->core1_shadow_ack,
                                 sizeof(eng->kit_mgr->core1_shadow_ack));
        }
        return;
    }
    if (ev->type == EVT_PANIC) {
        for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) eng->voices[t].active = 0U;
        for (uint8_t p = 0; p < MD16_POLY_VOICES; ++p) eng->poly_voices[p].active = 0U;
        return;
    }

    /* Bit 7 on ev->track routes into the 6-voice polyphonic pool (chords & overlapping tails) */
    if ((ev->track & 0x80U) != 0U && ev->type == EVT_NOTE_ON) {
        uint8_t src_trk = ev->track & 0x0FU;
        uint8_t slot = 0xFFU;
        for (uint8_t i = 0; i < MD16_POLY_VOICES; ++i) {
            uint8_t idx = (uint8_t)((eng->poly_rr + i) % MD16_POLY_VOICES);
            if (eng->poly_voices[idx].active == 0U) { slot = idx; break; }
        }
        if (slot == 0xFFU) {
            float lowest = 1e9f;
            slot = 0U;
            for (uint8_t i = 0; i < MD16_POLY_VOICES; ++i) {
                if (eng->poly_voices[i].amp_env < lowest) {
                    lowest = eng->poly_voices[i].amp_env;
                    slot = i;
                }
            }
        }
        eng->poly_rr = (uint8_t)((slot + 1U) % MD16_POLY_VOICES);
        TrackDSP *pv = &eng->poly_voices[slot];
        pv->machine_id    = ev->machine_id;
        pv->vel_gain_q7   = ev->velocity;
        pv->vol           = ev->vol;
        pv->pan           = ev->pan;
        pv->fltw          = ev->fltw;
        pv->pl_mask       = 0U;
        pv->am_depth_freq = ev->am_depth_freq;
        pv->eq_freq_gain  = ev->eq_freq_gain;
        pv->send_split    = ev->send_split;
        pv->slide_rem     = 0U;
        pv->pitch_f       = (float)ev->params[0];
        pv->pitch_target  = (float)ev->params[0];
        pv->retrig_rem    = 0U;
        pv->delay_samples = 0U;
        for (uint8_t k = 0; k < 8U; ++k) {
            pv->base_params[k] = ev->params[k];
            pv->eff_params[k]  = ev->params[k];
        }
        pv->eff_params[8]  = ev->vol;
        pv->eff_params[9]  = (uint8_t)(ev->pan + 64);
        pv->eff_params[10] = ev->fltw;
        pv->eff_params[11] = 0U;
        if (pv->active == 0U) {
            pv->fx.svf.ic1eq = 0.0f; pv->fx.svf.ic2eq = 0.0f;
            pv->fx.eq_svf.ic1eq = 0.0f; pv->fx.eq_svf.ic2eq = 0.0f;
            pv->fx.hold_sample = 0.0f; pv->fx.phase_acc = 0.0f;
        }
        dsp_machine_trigger(pv, (uint8_t)(16U + slot), &eng->shared);
        (void)src_trk;
        return;
    }

    uint8_t trk = ev->track & 0x0FU;
    TrackDSP *v = &eng->voices[trk];

    if (ev->type == EVT_CHOKE) {
        if (v->active == 1U) v->active = 2U;
        v->retrig_rem = 0U;
        return;
    }

    /* Latch params, slide ramp, and P-Lock immunity mask (change machine_id only on NOTE_ON) */
    if (ev->type == EVT_NOTE_ON) {
        v->machine_id = ev->machine_id;
    }
    v->vel_gain_q7   = ev->velocity;
    v->vol           = ev->vol;
    v->pan           = ev->pan;
    v->fltw          = ev->fltw;
    v->pl_mask       = ev->pl_mask;
    v->am_depth_freq = ev->am_depth_freq;
    v->eq_freq_gain  = ev->eq_freq_gain;
    v->send_split    = ev->send_split;
    for (uint8_t p = 0; p < 8U; ++p) v->base_params[p] = ev->params[p];

    if (ev->type == EVT_NOTE_ON) {
        v->pitch_f      = (float)ev->params[0];
        v->pitch_target = (float)ev->params[0];
    }
    if (ev->slide_blocks > 0U) {
        float inv_b = 1.0f / (float)ev->slide_blocks;
        for (int p = 0; p < 8; ++p) {
            v->slide_val[p]  = (float)ev->params[p];
            v->slide_step[p] = ((float)ev->slide_target[p] - (float)ev->params[p]) * inv_b;
        }
        v->slide_rem = ev->slide_blocks;
    } else {
        v->slide_rem = 0U;
    }

    /* Owner track LFO fires on both EVT_NOTE_ON and EVT_SLIDE_ONLY (trigless lock) */
    fire_owner_lfo(&eng->lfos[trk]);

    if (ev->type == EVT_NOTE_ON) {
        uint16_t period = (uint16_t)((ev->retrig_time > 0U ? ev->retrig_time : 4U) * 176U);
        v->retrig_rem    = ev->retrig_cnt;
        v->retrig_period = period;
        v->retrig_timer  = period;
        v->delay_samples = ev->sample_offset & 63U;

        /* Pre-seed eff_params[0..7] INCLUDING active cross-track LFO modulation at trigger time */
        int16_t trig_p[8];
        for (int p = 0; p < 8; ++p) trig_p[p] = v->base_params[p];
        for (uint8_t l = 0; l < MD16_NUM_TRACKS; ++l) {
            const LfoState *lfo = &eng->lfos[l];
            if (lfo->depth != 0 && (lfo->target_track & 0x0FU) == trk && lfo->target_param < 8U) {
                float lv = (lfo->mode == 2U) ? lfo->sh_val : lfo->last_out;
                trig_p[lfo->target_param] += (int16_t)(lv * (float)lfo->depth);
            }
        }
        for (int p = 0; p < 8; ++p) v->eff_params[p] = md16_clamp_u7(trig_p[p]);

        /* Only real audio machines choke/steal voices */
        if (v->machine_id != M_RAM_REC && !md16_is_ctrl_or_midi(v->machine_id)) {
            apply_choke_group(eng, trk);
            enforce_voice_cap(eng, trk);
        }
        dsp_machine_trigger(v, trk, &eng->shared);
    }
}

MD16_AUDIO_DATA static const uint8_t g_master_offsets[13] = {
    (uint8_t)offsetof(MasterConfig, echo_time),
    (uint8_t)offsetof(MasterConfig, echo_fb),
    (uint8_t)offsetof(MasterConfig, echo_filt),
    (uint8_t)offsetof(MasterConfig, echo_lvl),
    (uint8_t)offsetof(MasterConfig, rbox_dec),
    (uint8_t)offsetof(MasterConfig, rbox_damp),
    (uint8_t)offsetof(MasterConfig, rbox_gate),
    (uint8_t)offsetof(MasterConfig, rbox_lev),
    (uint8_t)offsetof(MasterConfig, dyn_thresh),
    (uint8_t)offsetof(MasterConfig, dyn_ratio),
    (uint8_t)offsetof(MasterConfig, dyn_lo),
    (uint8_t)offsetof(MasterConfig, dyn_hi),
    (uint8_t)offsetof(MasterConfig, dyn_makeup)
};

MD16_AT_RAM static void handle_param_cmd(DspEngine *eng, const ParamCmd *c) {
    if (c->cmd == CMD_XIP_MUTE) {
        uint8_t m = c->value ? 1U : 0U;
        eng->shared.xip_mute = m;
        MD16_MEM_BARRIER();
        eng->shared.xip_muted_ack = m;
        MD16_MEM_BARRIER();
        fm1_hal_dcache_clean((const void *)&eng->shared.xip_muted_ack,
                             sizeof(eng->shared.xip_muted_ack));
        return;
    }
    if (c->cmd == CMD_SET_MASTER) {
        if (c->index < 13U) {
            uint8_t *base = (uint8_t *)&eng->master_live;
            base[g_master_offsets[c->index]] = md16_clamp_u7(c->value);
        }
        return;
    }
    if (c->cmd == CMD_CTRL_DELTA) {
        uint8_t p = c->index & 7U;
        int8_t delta = (int8_t)c->value;
        uint16_t excl = eng->active_kit ? eng->active_kit->ctrl_all_mask : 0U;
        for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
            if ((excl >> t) & 1U) continue;
            TrackDSP *v = &eng->voices[t];
            if ((v->pl_mask >> p) & 1U) continue; /* P-Lock island immunity */
            int32_t base = eng->active_kit ? eng->active_kit->tracks[t].params[p] : v->base_params[p];
            v->base_params[p] = md16_clamp_u7(base + delta);
        }
        return;
    }
    if (c->cmd == CMD_SET_PARAM && c->track < MD16_NUM_TRACKS) {
        TrackDSP *v = &eng->voices[c->track];
        uint8_t val = md16_clamp_u7(c->value);
        if (c->index < 8U)       v->base_params[c->index] = val;
        else if (c->index == 8)  v->vol  = val;
        else if (c->index == 9)  v->pan  = (int8_t)val - 64;
        else if (c->index == 10) v->fltw = val;
        else if (c->index == 11) v->am_depth_freq = c->value;
        else if (c->index == 12) v->eq_freq_gain  = c->value;
        else if (c->index == 13) v->send_split    = c->value;
    } else if (c->cmd == CMD_SET_LFO && c->track < MD16_NUM_TRACKS) {
        LfoState *lfo = &eng->lfos[c->track];
        uint8_t val = md16_clamp_u7(c->value);
        if (c->index == 0U)      lfo->speed = val;
        else if (c->index == 1U) lfo->depth = (int8_t)val - 64;
        else if (c->index == 2U) {
            lfo->target_track = (c->value >> 4) & 0x0FU;
            lfo->target_param = c->value & 0x0FU;
            if (lfo->target_param >= 12U) lfo->target_param = 0U;
        } else if (c->index == 3U) {
            lfo->shape = (c->value >> 4) & 0x07U;
            lfo->mode  = c->value & 0x03U;
        }
    }
}

MD16_AT_RAM static void update_block_lfos_and_slides(DspEngine *eng) {
    int16_t eff_acc[MD16_NUM_TRACKS][12];
    float   pitch_acc[MD16_NUM_TRACKS];

    /* 1. Advance fractional parameter slides & copy base params */
    for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
        TrackDSP *v = &eng->voices[t];
        if (v->slide_rem > 0U) {
            for (int p = 0; p < 8; ++p) {
                v->slide_val[p] = md16_clampf(v->slide_val[p] + v->slide_step[p], 0.0f, 127.0f);
                v->base_params[p] = (uint8_t)(v->slide_val[p] + 0.5f);
            }
            pitch_acc[t] = v->slide_val[0];
            v->slide_rem--;
        } else {
            pitch_acc[t] = (float)v->base_params[0];
        }
        for (int p = 0; p < 8; ++p) eff_acc[t][p] = v->base_params[p];
        eff_acc[t][8]  = v->vol;
        eff_acc[t][9]  = (int16_t)v->pan + 64;
        eff_acc[t][10] = v->fltw;
        eff_acc[t][11] = (int16_t)((v->am_depth_freq >> 4) << 3);
    }

    /* 2. Advance all 16 cross-routable LFOs at block rate (689.06 Hz) */
    const float inv_blk_sr = (float)MD16_BLOCK_SIZE / (float)MD16_SAMPLE_RATE;
    for (uint8_t l = 0; l < MD16_NUM_TRACKS; ++l) {
        LfoState *lfo = &eng->lfos[l];
        if (lfo->depth == 0) continue;
        float hz = 0.08f + ((float)lfo->speed * (float)lfo->speed) * 0.0022f;
        lfo->phase += hz * inv_blk_sr;
        bool wrapped = false;
        if (lfo->phase >= 1.0f) {
            lfo->phase -= 1.0f;
            wrapped = true;
        }
        float wave = 0.0f;
        switch (lfo->shape) {
            case 0: /* Triangle */
                wave = (lfo->phase < 0.5f) ? (4.0f * lfo->phase - 1.0f) : (3.0f - 4.0f * lfo->phase);
                break;
            case 1: /* Saw down */
                wave = 1.0f - 2.0f * lfo->phase;
                break;
            case 2: /* Square */
                wave = (lfo->phase < 0.5f) ? 1.0f : -1.0f;
                break;
            case 3: /* Exp decay */
                wave = (1.0f - lfo->phase) * (1.0f - lfo->phase) * 2.0f - 1.0f;
                break;
            case 4: /* Ramp up */
                wave = 2.0f * lfo->phase - 1.0f;
                break;
            default: /* S&H (never overwrite sh_val when HOLD mode is active) */
                if (wrapped && lfo->mode != 2U) lfo->sh_val = noise_white(&lfo->rng);
                wave = lfo->sh_val;
                break;
        }
        lfo->last_out = wave;
        float val = (lfo->mode == 2U) ? lfo->sh_val : wave;
        float fdelta = val * (float)lfo->depth;
        int16_t delta = (int16_t)fdelta;
        uint8_t tt = lfo->target_track & 0x0FU;
        uint8_t tp = lfo->target_param;
        if (tp < 12U) eff_acc[tt][tp] += delta;
        if (tp == 0U) pitch_acc[tt] += fdelta;
    }

    /* 3. Clamp eff_acc -> voices[t].eff_params[0..11] & continuous pitch_target */
    for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
        for (int p = 0; p < 12; ++p) {
            eng->voices[t].eff_params[p] = md16_clamp_u7(eff_acc[t][p]);
        }
        eng->voices[t].pitch_target = md16_clampf(pitch_acc[t], 0.0f, 127.0f);
    }
}

MD16_AT_RAM void dsp_engine_process_block(DspEngine *eng, int16_t *out_interleaved_stereo) {
    /* 1. Drain lock-free SPSC queues (with explicit D-cache coherency & barriers) */
    if (eng->trig_q) {
        fm1_hal_dcache_invalidate((void *)&eng->trig_q->head, sizeof(eng->trig_q->head));
        while (eng->trig_q->tail != eng->trig_q->head) {
            MD16_MEM_BARRIER();
            uint32_t t = eng->trig_q->tail;
            fm1_hal_dcache_invalidate(&eng->trig_q->buf[t], sizeof(TriggerEvent));
            TriggerEvent ev = eng->trig_q->buf[t];
            MD16_MEM_BARRIER();
            eng->trig_q->tail = (t + 1U) & 63U;
            fm1_hal_dcache_clean((const void *)&eng->trig_q->tail, sizeof(eng->trig_q->tail));
            handle_trigger_event(eng, &ev);
        }
    }
    if (eng->param_q) {
        fm1_hal_dcache_invalidate((void *)&eng->param_q->head, sizeof(eng->param_q->head));
        while (eng->param_q->tail != eng->param_q->head) {
            MD16_MEM_BARRIER();
            uint32_t t = eng->param_q->tail;
            fm1_hal_dcache_invalidate(&eng->param_q->buf[t], sizeof(ParamCmd));
            ParamCmd cmd = eng->param_q->buf[t];
            MD16_MEM_BARRIER();
            eng->param_q->tail = (t + 1U) & 31U;
            fm1_hal_dcache_clean((const void *)&eng->param_q->tail, sizeof(eng->param_q->tail));
            handle_param_cmd(eng, &cmd);
        }
    }

    /* 2. Block-rate 16 Cross-LFOs & fractional Parameter Slides */
    update_block_lfos_and_slides(eng);

    /* 3. Clear block scratch buses inline (zero libc memset calls in .volatile_ram_code) */
    float mix_l[MD16_BLOCK_SIZE];
    float mix_r[MD16_BLOCK_SIZE];
    float echo_l[MD16_BLOCK_SIZE];
    float echo_r[MD16_BLOCK_SIZE];
    float rbox_in[MD16_BLOCK_SIZE];
    for (uint32_t i = 0; i < MD16_BLOCK_SIZE; ++i) {
        mix_l[i] = 0.0f;
        mix_r[i] = 0.0f;
        echo_l[i] = 0.0f;
        echo_r[i] = 0.0f;
        rbox_in[i] = 0.0f;
    }

    /* 4. Render active tracks + per-track FX */
    uint8_t active_cnt = 0U;
    uint16_t vu_mask = 0U;

    for (uint8_t t = 0; t < MD16_NUM_TRACKS; ++t) {
        TrackDSP *v = &eng->voices[t];
        if (!v->active && v->retrig_rem == 0U) continue;
        if (v->active) active_cnt++;
        float peak = 0.0f;

        for (uint32_t n = 0; n < MD16_BLOCK_SIZE; ++n) {
            /* Intra-block micro-timing / swing delay */
            if (v->delay_samples > 0U) {
                v->delay_samples--;
                continue;
            }
            /* Ratchet retrigger countdown (runs even if short voice finished before retrig) */
            if (v->retrig_rem > 0U && v->active != 2U) {
                if (v->retrig_timer == 0U) {
                    v->retrig_rem--;
                    v->retrig_timer = (v->retrig_period > 0U) ? v->retrig_period : 704U;
                    dsp_machine_trigger(v, t, &eng->shared);
                } else {
                    v->retrig_timer--;
                }
            }
            if (!v->active) continue;
            float s = dsp_machine_sample(v, &eng->shared);
            float a = md16_fabsf(s);
            if (a > peak) peak = a;
            dsp_track_fx_sample(v, s, &mix_l[n], &mix_r[n],
                                &echo_l[n], &echo_r[n], &rbox_in[n]);
        }
        if (peak > 0.05f) vu_mask |= (uint16_t)(1U << t);
    }

    /* 4b. Render 6-voice polyphonic pool: SUM voices first, then run Track FX ONCE!
     * (Cuts polyphonic Core 1 ISR CPU by ~75% -> zero 128-sample DMA overrun buzz!) */
    uint8_t poly_active = 0U;
    TrackDSP *poly_fx_ref = NULL;
    for (uint8_t p = 0; p < MD16_POLY_VOICES; ++p) {
        if (eng->poly_voices[p].active) {
            poly_active++;
            if (!poly_fx_ref) poly_fx_ref = &eng->poly_voices[p];
        }
    }
    if (poly_active > 0U && poly_fx_ref) {
        MD16_AUDIO_DATA static const float k_poly_scale[11] = {
            1.00f, 0.72f, 0.56f, 0.46f, 0.40f, 0.36f, 0.33f, 0.30f, 0.28f, 0.26f, 0.25f
        };
        float poly_gain = k_poly_scale[poly_active <= 10U ? poly_active : 10U];
        float poly_sum[MD16_BLOCK_SIZE];
        for (uint32_t n = 0; n < MD16_BLOCK_SIZE; ++n) poly_sum[n] = 0.0f;

        for (uint8_t p = 0; p < MD16_POLY_VOICES; ++p) {
            TrackDSP *pv = &eng->poly_voices[p];
            if (!pv->active) continue;
            active_cnt++;
            for (uint32_t n = 0; n < MD16_BLOCK_SIZE; ++n) {
                float s = dsp_machine_sample(pv, &eng->shared);
                if (pv->active == 2U) {
                    pv->choke_gain -= (1.0f / 88.0f);
                    if (pv->choke_gain <= 0.0f) { pv->choke_gain = 0.0f; pv->active = 0U; break; }
                    s *= pv->choke_gain;
                }
                poly_sum[n] += s * poly_gain;
            }
        }
        /* Run Track FX chain ONCE on the summed poly bus using poly_voices[0]'s persistent FX state */
        TrackDSP *fx_v = &eng->poly_voices[0];
        if (fx_v != poly_fx_ref) {
            for (uint8_t k = 4U; k < 12U; ++k) fx_v->eff_params[k] = poly_fx_ref->eff_params[k];
            fx_v->am_depth_freq = poly_fx_ref->am_depth_freq;
            fx_v->eq_freq_gain  = poly_fx_ref->eq_freq_gain;
            fx_v->send_split    = poly_fx_ref->send_split;
        }
        for (uint32_t n = 0; n < MD16_BLOCK_SIZE; ++n) {
            dsp_track_fx_sample(fx_v, poly_sum[n], &mix_l[n], &mix_r[n],
                                &echo_l[n], &echo_r[n], &rbox_in[n]);
        }
    }

    eng->active_voice_count = active_cnt;
    eng->vu_peak_mask       = vu_mask;

    /* 5. Master Bus (RHYTHM ECHO + RBOX Gatebox Reverb + DYNAMIX + UW Loopback) */
    dsp_master_process_block(&eng->mfx, &eng->master_live, &eng->shared,
                             mix_l, mix_r, echo_l, echo_r, rbox_in,
                             out_interleaved_stereo);

    /* 6. Capture downsampled mono master trace for Core 0 live oscilloscope */
    uint8_t sw = eng->scope_wr;
    for (uint32_t i = 0U; i < MD16_BLOCK_SIZE; i += 4U) {
        int32_t mono = ((int32_t)out_interleaved_stereo[i * 2U] +
                        (int32_t)out_interleaved_stereo[i * 2U + 1U]) >> 9;
        if (mono > 127) mono = 127;
        if (mono < -127) mono = -127;
        eng->scope_buf[sw & 63U] = (int8_t)mono;
        sw++;
    }
    eng->scope_wr = sw;
}
