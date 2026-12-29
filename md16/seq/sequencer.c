/**
 * @file sequencer.c
 * @brief Full 16-track 64-step Machinedrum sequencer implementation.
 *
 * Implements:
 *  - Polymetric per-track lengths (1..64) + scale dividers (1x, 2x, 1/2x, 3/4x)
 *  - Per-step Swing mask, Micro-Timing, and Conditional Trigs (prob, FILL, 1:2..4:4)
 *  - Parameter Slide lookahead & Trigless Locks (EVT_SLIDE_ONLY)
 *  - Control & MIDI Machines (M_CTR_AL, M_CTR_8P, M_CTR_FX, M_MIDI)
 *  - Track-Triggers-Track layering (Kit.trig_link[16]) with cycle guard
 *  - 64-Link Live Pattern Chaining (LOOP, ONE-SHOT, BREAKOUT) & 64-Row Song Mode
 *  - Track Step Rotation (+/-1 step preserving trig, accent, slide, and P-Locks)
 */
#include "sequencer.h"
#include "../dsp/dsp_math.h"
#include <string.h>

void sequencer_pattern_init(Pattern *p, uint8_t len) {
    memset(p, 0, sizeof(*p));
    if (len == 0U || len > 64U) len = 16U;
    p->master_len = len;
    p->swing_mask = 0xAAAAAAAAAAAAAAAAULL; /* Every even 16th swings by default */
    p->swing_amt  = 50U;                   /* 50% = straight */
    p->accent_lvl = 96U;
    for (uint8_t t = 0; t < 16U; ++t) {
        p->trk_len[t] = len;
    }
}

void sequencer_init(Sequencer *seq, KitManager *km, PLockStore *pl,
                    TriggerSPSC *tq, ParamSPSC *pq, MidiRouter *midi) {
    memset(seq, 0, sizeof(*seq));
    seq->km             = km;
    seq->pl             = pl;
    seq->tq             = tq;
    seq->pq             = pq;
    seq->midi           = midi;
    seq->queued_pat     = 0xFFU;
    seq->global_bpm_x10 = 1320U;
    seq->rng_state      = 0x5EED1616U;
    for (uint8_t p = 0; p < 16U; ++p) {
        sequencer_pattern_init(&seq->patterns[p], 16U);
    }
}

static void sync_pattern_kit(Sequencer *seq) {
    if (!seq->bank_kits || !seq->km) return;
    uint8_t new_kid = seq->patterns[seq->cur_pat & 0x0FU].kit_id & 0x0FU;
    if (new_kid != seq->km->active_kit_id) {
        seq->km->kit_saved     = seq->bank_kits[new_kid];
        seq->km->active_kit_id = new_kid;
        if (!kit_reload_atomic(seq->km, seq->tq)) {
            seq->km->reload_pending = 1U;
        }
    }
}

void sequencer_select_pattern_now(Sequencer *seq, uint8_t pat_id) {
    if (pat_id >= 16U) return;
    seq->cur_pat = pat_id;
    sync_pattern_kit(seq);
}

static void reset_track_steps_mod(Sequencer *seq, uint8_t master_step) {
    const Pattern *p = &seq->patterns[seq->cur_pat & 0x0FU];
    for (uint8_t t = 0; t < 16U; ++t) {
        uint8_t tlen = p->trk_len[t];
        if (tlen == 0U || tlen > 64U) tlen = 16U;
        seq->trk_step[t] = (uint8_t)(master_step % tlen);
    }
}

void sequencer_start(Sequencer *seq) {
    seq->playing       = 1U;
    seq->master_step   = 0U;
    seq->sample_accum  = 0.0f;
    seq->cycle_count   = 0U;
    seq->chain_pos     = 0U;
    seq->chain_rep_cur = 0U;
    seq->song_row_idx  = 0U;
    seq->song_rep_cur  = 0U;
    memset(seq->trk_step, 0, sizeof(seq->trk_step));

    if (seq->song_mode_active && seq->song_row_count > 0U) {
        const SongRow *r = &seq->song_rows[0];
        if (r->pat_id == 0xFEU) {
            seq->song_row_idx = (r->loop_target < seq->song_row_count) ? r->loop_target : 0U;
            r = &seq->song_rows[seq->song_row_idx];
        }
        if (r->pat_id >= 16U) {
            sequencer_stop(seq);
            return;
        }
        seq->cur_pat     = r->pat_id;
        seq->master_step = r->start_step & 63U;
        seq->mute_mask   = r->mute_mask;
        if (r->bpm_x10 > 0U) seq->global_bpm_x10 = r->bpm_x10;
        reset_track_steps_mod(seq, seq->master_step);
    } else if (seq->chain_len > 0U) {
        seq->cur_pat = seq->chain[0].pat_id & 0x0FU;
    }
    sync_pattern_kit(seq);
}

void sequencer_stop(Sequencer *seq) {
    seq->playing = 0U;
    if (seq->midi) midi_router_all_notes_off(seq->midi);
}

void sequencer_chain_clear(Sequencer *seq) {
    seq->chain_len     = 0U;
    /* Mark pending chain start (0xFFU) when cleared during playback so chain[0] plays first */
    seq->chain_pos     = seq->playing ? 0xFFU : 0U;
    seq->chain_rep_cur = 0U;
}

bool sequencer_chain_push(Sequencer *seq, uint8_t pat_id, uint8_t repeats) {
    if (seq->chain_len >= MD16_MAX_CHAIN_LINKS || pat_id >= 16U) return false;
    seq->chain[seq->chain_len].pat_id  = pat_id;
    seq->chain[seq->chain_len].repeats = (repeats == 0U) ? 1U : repeats;
    seq->chain_len++;
    return true;
}

void sequencer_queue_pattern(Sequencer *seq, uint8_t pat_id) {
    if (pat_id >= 16U) return;
    if (seq->chain_mode == CHAIN_BREAKOUT) {
        sequencer_chain_clear(seq);
    }
    seq->queued_pat = pat_id;
}

void sequencer_song_clear(Sequencer *seq) {
    seq->song_row_count = 0U;
    seq->song_row_idx   = 0U;
    seq->song_rep_cur   = 0U;
}

bool sequencer_song_add_row(Sequencer *seq, const SongRow *row) {
    if (!row || seq->song_row_count >= MD16_MAX_SONG_ROWS) return false;
    seq->song_rows[seq->song_row_count++] = *row;
    return true;
}

void sequencer_song_enable(Sequencer *seq, bool enable) {
    seq->song_mode_active = enable ? 1U : 0U;
}

static float samples_per_step(const Sequencer *seq, const Pattern *pat) {
    uint16_t bpm10 = (pat->bpm_x10 > 0U) ? pat->bpm_x10 : seq->global_bpm_x10;
    if (bpm10 < 300U) bpm10 = 300U;
    float bpm = (float)bpm10 * 0.1f;
    float base = ((float)MD16_SAMPLE_RATE * 60.0f) / (bpm * 4.0f); /* 16th note */
    switch (pat->scale_div) {
        case 1: return base * 0.5f;   /* 2x (32nd) */
        case 2: return base * 2.0f;   /* 1/2x (8th) */
        case 3: return base * 1.3333f;/* 3/4x */
        default: return base;
    }
}

static bool eval_condition(Sequencer *seq, uint8_t cond) {
    if (cond == 0U) return true;
    if (cond <= 100U) {
        /* 1..100% probability */
        uint32_t x = seq->rng_state;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        seq->rng_state = x;
        return ((x % 100U) < cond);
    }
    /* Deterministic Elektron-style conditions (101..110) */
    switch (cond) {
        case 101: return seq->fill_held != 0U;             /* FILL */
        case 102: return seq->fill_held == 0U;             /* !FILL */
        case 103: return (seq->cycle_count & 1U) == 0U;    /* 1:2 */
        case 104: return (seq->cycle_count & 1U) == 1U;    /* 2:2 */
        case 105: return (seq->cycle_count & 3U) == 0U;    /* 1:4 */
        case 106: return (seq->cycle_count & 3U) == 3U;    /* 4:4 */
        default:  return true;
    }
}

static void populate_slide_lookahead(const Sequencer *seq, const Pattern *pat,
                                     uint8_t trk, uint8_t step,
                                     uint16_t blocks_per_step, TriggerEvent *ev) {
    if (((pat->slide[trk] >> step) & 1ULL) == 0ULL) return;
    uint8_t tlen = pat->trk_len[trk];
    if (tlen == 0U || tlen > 64U) tlen = 16U;

    /* Find next triggered or P-Locked step within tlen */
    for (uint8_t dist = 1U; dist <= tlen; ++dist) {
        uint8_t next_s = (uint8_t)((step + dist) % tlen);
        bool has_trig  = ((pat->trig[trk] >> next_s) & 1ULL) != 0ULL;
        bool has_plock = ((seq->pl->step_bitmap[seq->cur_pat][trk] >> next_s) & 1ULL) != 0ULL;
        if (has_trig || has_plock) {
            TriggerEvent next_ev;
            kit_eval_step_params(seq->km, seq->pl, pat, seq->cur_pat, trk, next_s,
                                 &next_ev, NULL, NULL, NULL, NULL);
            memcpy(ev->slide_target, next_ev.params, 8);
            uint32_t blks = (uint32_t)dist * (uint32_t)blocks_per_step;
            ev->slide_blocks = (blks > 65535U) ? 65535U : (uint16_t)blks;
            return;
        }
    }
}

static void dispatch_control_or_midi(Sequencer *seq, uint8_t trk,
                                     const TrackConfig *tc, const TriggerEvent *ev) {
    if (tc->machine_id == M_CTR_AL) {
        /* Sequenced Control All: P-Locks on this track drive live ctrl_all_delta[0..7] */
        for (uint8_t p = 0; p < 8U; ++p) {
            if ((ev->pl_mask >> p) & 1U) {
                int8_t delta = (int8_t)ev->params[p] - 64;
                seq->km->ctrl_all_delta[p] = delta;
                ParamCmd cmd = { CMD_CTRL_DELTA, 0xFFU, p, (uint8_t)delta, 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
            }
        }
    } else if (tc->machine_id == M_CTR_8P) {
        /* 8-Param Cross-Track Macro Controller (keep kit_live in sync for 0..10) */
        for (uint8_t i = 0; i < 8U; ++i) {
            uint8_t target_trk = (tc->aux[i] >> 4) & 0x0FU;
            uint8_t target_par = tc->aux[i] & 0x0FU;
            if (target_par < 11U) {
                TrackConfig *dst = &seq->km->kit_live.tracks[target_trk];
                if (target_par < 8U)        dst->params[target_par] = ev->params[i];
                else if (target_par == 8U)  dst->vol  = ev->params[i];
                else if (target_par == 9U)  dst->pan  = (int8_t)ev->params[i] - 64;
                else if (target_par == 10U) dst->fltw = ev->params[i];
                ParamCmd cmd = { CMD_SET_PARAM, target_trk, target_par, ev->params[i], 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
            }
        }
    } else if (tc->machine_id == M_CTR_FX) {
        /* Master FX Automation: P1[0..3]=ECHO, P2[0..3]=RBOX -> push CMD_SET_MASTER to Core 1 */
        MasterConfig *m = &seq->km->kit_live.master;
        if (ev->pl_mask & (1U << 0)) m->echo_time = ev->params[0];
        if (ev->pl_mask & (1U << 1)) m->echo_fb   = ev->params[1];
        if (ev->pl_mask & (1U << 2)) m->echo_filt = ev->params[2];
        if (ev->pl_mask & (1U << 3)) m->echo_lvl  = ev->params[3];
        if (ev->pl_mask & (1U << 4)) m->rbox_dec  = ev->params[4];
        if (ev->pl_mask & (1U << 5)) m->rbox_damp = ev->params[5];
        if (ev->pl_mask & (1U << 6)) m->rbox_gate = ev->params[6];
        if (ev->pl_mask & (1U << 7)) m->rbox_lev  = ev->params[7];
        for (uint8_t p = 0; p < 8U; ++p) {
            if (ev->pl_mask & (1U << p)) {
                ParamCmd cmd = { CMD_SET_MASTER, 0xFFU, p, ev->params[p], 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
            }
        }
    } else if (tc->machine_id == M_MIDI && seq->midi) {
        midi_router_send_track(seq->midi, trk, tc, ev);
    }
}

static void fire_track_step(Sequencer *seq, const Pattern *pat, uint8_t trk,
                            uint8_t step, uint16_t blocks_per_step) {
    if ((seq->mute_mask >> trk) & 1U) return;

    bool has_trig  = ((pat->trig[trk] >> step) & 1ULL) != 0ULL;
    bool has_plock = ((seq->pl->step_bitmap[seq->cur_pat][trk] >> step) & 1ULL) != 0ULL;
    if (!has_trig && !has_plock) return;

    TriggerEvent ev;
    uint8_t lfo_s = 0xFFU, cond = 0U;
    int8_t  lfo_d = 0, micro_time = 0;

    /* Single P-Lock + Ctrl-All + Accent evaluation returning full 32-bit mask */
    uint32_t pl_mask = kit_eval_step_params(seq->km, seq->pl, pat, seq->cur_pat, trk, step,
                                            &ev, &lfo_s, &lfo_d, &micro_time, &cond);
    if (!eval_condition(seq, cond)) return;

    if (pl_mask & (1UL << PL_LFO_S)) {
        ParamCmd c = { CMD_SET_LFO, trk, 0U, lfo_s, 0U, 0U };
        dsp_spsc_push_cmd(seq->pq, &c);
    }
    if (pl_mask & (1UL << PL_LFO_D)) {
        ParamCmd c = { CMD_SET_LFO, trk, 1U, (uint8_t)(lfo_d + 64), 0U, 0U };
        dsp_spsc_push_cmd(seq->pq, &c);
    }

    /* Apply per-step Swing & Micro-Timing into sample_offset (0..63) */
    int32_t offset = micro_time;
    if (((pat->swing_mask >> step) & 1ULL) != 0ULL && pat->swing_amt > 50U) {
        offset += (int32_t)((pat->swing_amt - 50U) * 2U);
    }
    if (offset < 0) offset = 0;
    if (offset > 63) offset = 63;
    ev.sample_offset = (uint8_t)offset;

    ev.type = has_trig ? EVT_NOTE_ON : EVT_SLIDE_ONLY;
    populate_slide_lookahead(seq, pat, trk, step, blocks_per_step, &ev);

    const TrackConfig *tc = &seq->km->kit_live.tracks[trk];
    if (tc->machine_id >= M_CTR_AL) {
        dispatch_control_or_midi(seq, trk, tc, &ev);
    } else {
        dsp_spsc_push_trig(seq->tq, &ev);
    }

    /* Track-Triggers-Track Layering (per-root visited mask; never blocks slave's own step) */
    if (has_trig) {
        uint16_t visited = (uint16_t)(1U << trk);
        uint16_t links   = seq->km->kit_live.trig_link[trk];
        for (uint8_t slave = 0; slave < 16U && links; ++slave) {
            if (((links >> slave) & 1U) && !((visited >> slave) & 1U) && !((seq->mute_mask >> slave) & 1U)) {
                visited |= (uint16_t)(1U << slave);
                TriggerEvent sev;
                kit_eval_step_params(seq->km, seq->pl, pat, seq->cur_pat, slave, step,
                                     &sev, NULL, NULL, NULL, NULL);
                sev.type          = EVT_NOTE_ON;
                sev.sample_offset = ev.sample_offset;
                const TrackConfig *stc = &seq->km->kit_live.tracks[slave];
                if (stc->machine_id >= M_CTR_AL) {
                    dispatch_control_or_midi(seq, slave, stc, &sev);
                } else {
                    dsp_spsc_push_trig(seq->tq, &sev);
                }
            }
        }
    }
}

static void handle_bar_boundary(Sequencer *seq) {
    seq->cycle_count++;

    /* 1. Bar-quantized RELOAD KIT */
    if (seq->km && seq->km->reload_pending) {
        kit_reload_atomic(seq->km, seq->tq);
    }

    /* 2. Song Mode takes priority when active */
    if (seq->song_mode_active && seq->song_row_count > 0U) {
        const SongRow *cur = &seq->song_rows[seq->song_row_idx];
        seq->song_rep_cur++;
        uint8_t target_reps = (cur->repeats == 0U) ? 1U : cur->repeats;
        if (seq->song_rep_cur >= target_reps) {
            seq->song_rep_cur = 0U;
            seq->song_row_idx++;
            if (seq->song_row_idx >= seq->song_row_count) {
                sequencer_stop(seq);
                return;
            }
            const SongRow *nxt = &seq->song_rows[seq->song_row_idx];
            if (nxt->pat_id == 0xFEU) { /* LOOP_TO */
                seq->song_row_idx = (nxt->loop_target < seq->song_row_count) ? nxt->loop_target : 0U;
                nxt = &seq->song_rows[seq->song_row_idx];
            }
            if (nxt->pat_id >= 16U) { /* HALT (0xFF) or chained non-pattern row */
                sequencer_stop(seq);
                return;
            }
            seq->cur_pat   = nxt->pat_id;
            seq->mute_mask = nxt->mute_mask;
            if (nxt->bpm_x10 > 0U) seq->global_bpm_x10 = nxt->bpm_x10;
        }
        const SongRow *active_row = &seq->song_rows[seq->song_row_idx];
        seq->master_step = active_row->start_step & 63U;
        reset_track_steps_mod(seq, seq->master_step);
        sync_pattern_kit(seq);
        return;
    }

    /* 3. Direct Queued Pattern */
    if (seq->queued_pat < 16U) {
        seq->cur_pat     = seq->queued_pat;
        seq->queued_pat  = 0xFFU;
        seq->master_step = 0U;
        memset(seq->trk_step, 0, sizeof(seq->trk_step));
        sync_pattern_kit(seq);
        return;
    }

    /* 4. Live Pattern Chain (64 links) */
    if (seq->chain_len > 0U) {
        if (seq->chain_pos == 0xFFU) {
            /* Freshly built live chain starts cleanly on chain[0] */
            seq->chain_pos     = 0U;
            seq->chain_rep_cur = 0U;
            seq->cur_pat       = seq->chain[0].pat_id & 0x0FU;
        } else {
            seq->chain_rep_cur++;
            if (seq->chain_rep_cur >= seq->chain[seq->chain_pos].repeats) {
                seq->chain_rep_cur = 0U;
                seq->chain_pos++;
                if (seq->chain_pos >= seq->chain_len) {
                    if (seq->chain_mode == CHAIN_ONE_SHOT) {
                        seq->chain_pos = (uint8_t)(seq->chain_len - 1U);
                        sequencer_stop(seq);
                        return;
                    }
                    seq->chain_pos = 0U; /* CHAIN_LOOP */
                }
                seq->cur_pat = seq->chain[seq->chain_pos].pat_id & 0x0FU;
            }
        }
    }

    seq->master_step = 0U;
    memset(seq->trk_step, 0, sizeof(seq->trk_step));
    sync_pattern_kit(seq);
}

void sequencer_advance_step(Sequencer *seq) {
    if (!seq->playing) return;
    const Pattern *pat = &seq->patterns[seq->cur_pat];
    uint16_t blks = (uint16_t)(samples_per_step(seq, pat) / (float)MD16_BLOCK_SIZE);
    if (blks == 0U) blks = 1U;

    if (seq->midi) midi_router_tick_gates(seq->midi);

    for (uint8_t t = 0; t < 16U; ++t) {
        fire_track_step(seq, pat, t, seq->trk_step[t], blks);
    }

    /* Advance polymetric per-track step counters */
    for (uint8_t t = 0; t < 16U; ++t) {
        uint8_t tlen = pat->trk_len[t];
        if (tlen == 0U || tlen > 64U) tlen = 16U;
        seq->trk_step[t] = (uint8_t)((seq->trk_step[t] + 1U) % tlen);
    }

    /* Check Song Row length override or Pattern master_len */
    uint8_t end_step = pat->master_len;
    if (end_step == 0U || end_step > 64U) end_step = 16U;
    if (seq->song_mode_active && seq->song_row_count > 0U) {
        const SongRow *r = &seq->song_rows[seq->song_row_idx];
        uint8_t slen = (r->length == 0U || r->length > 64U) ? end_step : r->length;
        uint8_t stop_at = (uint8_t)((r->start_step + slen) & 63U);
        seq->master_step = (uint8_t)((seq->master_step + 1U) & 63U);
        if (seq->master_step == stop_at) {
            handle_bar_boundary(seq);
        }
        return;
    }

    seq->master_step++;
    if (seq->master_step >= end_step) {
        handle_bar_boundary(seq);
    }
}

void sequencer_advance_samples(Sequencer *seq, uint32_t num_samples) {
    if (!seq->playing) return;

    if (seq->sample_accum <= 0.0f) {
        sequencer_advance_step(seq);
        if (!seq->playing) return;
        seq->sample_accum += samples_per_step(seq, &seq->patterns[seq->cur_pat]);
    }
    seq->sample_accum -= (float)num_samples;
    while (seq->playing && seq->sample_accum <= 0.0f) {
        sequencer_advance_step(seq);
        if (!seq->playing) return;
        seq->sample_accum += samples_per_step(seq, &seq->patterns[seq->cur_pat]);
    }
}

static uint64_t rotate_mask_len(uint64_t m, uint8_t len, int8_t dir) {
    uint64_t out = 0ULL;
    for (uint8_t s = 0; s < len; ++s) {
        if ((m >> s) & 1ULL) {
            uint8_t dst = (dir > 0) ? (uint8_t)((s + 1U) % len)
                                    : (uint8_t)((s + len - 1U) % len);
            out |= (1ULL << dst);
        }
    }
    return out;
}

void sequencer_rotate_track(Sequencer *seq, uint8_t pat_id, uint8_t trk, int8_t dir) {
    if (pat_id >= 16U || trk >= 16U || dir == 0) return;
    Pattern *p = &seq->patterns[pat_id];
    uint8_t len = p->trk_len[trk];
    if (len == 0U || len > 64U) len = 16U;

    /* 1. Rotate trig, accent, slide bitmasks */
    p->trig[trk]   = rotate_mask_len(p->trig[trk], len, dir);
    p->accent[trk] = rotate_mask_len(p->accent[trk], len, dir);
    p->slide[trk]  = rotate_mask_len(p->slide[trk], len, dir);

    /* 2. In-place unlink & re-link of ALL P-Lock nodes (zero extra RAM, zero 256-cap loss) */
    uint16_t list_head = PLOCK_NIL;
    for (uint8_t s = 0; s < len; ++s) {
        if (((seq->pl->step_bitmap[pat_id][trk] >> s) & 1ULL) == 0ULL) continue;
        uint16_t key = (uint16_t)(((uint16_t)pat_id << 10) | ((uint16_t)trk << 6) | s);
        uint32_t x = ((uint32_t)(key >> 7) ^ key) * 0x45d9f3bU;
        uint32_t b = (x ^ (x >> 11)) & (PLOCK_BUCKET_COUNT - 1U);
        uint16_t prev = PLOCK_NIL, cur = seq->pl->bucket_head[b];
        while (cur != PLOCK_NIL) {
            uint16_t nxt = seq->pl->pool[cur].next;
            if (seq->pl->pool[cur].key == key) {
                if (prev == PLOCK_NIL) seq->pl->bucket_head[b] = nxt;
                else                   seq->pl->pool[prev].next = nxt;
                seq->pl->pool[cur].next = list_head;
                list_head = cur;
            } else {
                prev = cur;
            }
            cur = nxt;
        }
        seq->pl->step_bitmap[pat_id][trk] &= ~(1ULL << s);
    }

    while (list_head != PLOCK_NIL) {
        uint16_t cur = list_head;
        list_head = seq->pl->pool[cur].next;
        uint8_t s   = (uint8_t)(seq->pl->pool[cur].key & 0x3FU);
        uint8_t dst = (dir > 0) ? (uint8_t)((s + 1U) % len)
                                : (uint8_t)((s + len - 1U) % len);
        uint16_t nkey = (uint16_t)(((uint16_t)pat_id << 10) | ((uint16_t)trk << 6) | dst);
        uint32_t x = ((uint32_t)(nkey >> 7) ^ nkey) * 0x45d9f3bU;
        uint32_t b = (x ^ (x >> 11)) & (PLOCK_BUCKET_COUNT - 1U);
        seq->pl->pool[cur].key  = nkey;
        seq->pl->pool[cur].next = seq->pl->bucket_head[b];
        seq->pl->bucket_head[b] = cur;
        seq->pl->step_bitmap[pat_id][trk] |= (1ULL << dst);
    }
}
