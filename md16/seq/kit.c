/**
 * @file kit.c
 * @brief Factory 16-track kit, P-Lock/Ctrl-All/Accent evaluation & atomic RELOAD KIT.
 */
#include "kit.h"
#include "plock.h"
#include "../dsp/dsp_math.h"
#include <string.h>

void kit_init_factory(Kit *k) {
    memset(k, 0, sizeof(*k));
    memcpy(k->name, "MD16-INIT  ", 12);

    static const uint8_t def_machines[16] = {
        M_TRX_BD,  M_TRX_SD,  M_TRX_TOM, M_TRX_TOM,
        M_TRX_TOM, M_TRX_CP,  M_TRX_RS,  M_TRX_CB,
        M_TRX_CH,  M_TRX_OH,  M_EFM_HH,  M_EFM_PERC,
        M_PI_MODAL, M_PI_KS,  M_E12_ROM, M_GND_SIN
    };

    for (uint8_t t = 0; t < 16U; ++t) {
        TrackConfig *tc = &k->tracks[t];
        tc->machine_id  = def_machines[t];
        tc->params[0]   = 52U; /* PTCH */
        tc->params[1]   = 52U; /* DEC */
        tc->params[2]   = 56U; /* SWP / SNAP / METL */
        tc->params[3]   = 56U; /* CLICK / TONE */
        tc->params[4]   = 0U;  /* DIST (clean default!) */
        tc->params[5]   = 0U;  /* DECIM */
        tc->params[6]   = 64U; /* FLTF bypass */
        tc->params[7]   = 10U; /* SEND (subtle clean FX) */
        tc->vol         = 96U;
        tc->pan         = 0;
        tc->fltw        = 16U;
        tc->eq_freq_gain = (8U << 4) | 8U; /* Neutral 1-band EQ */
        tc->lfo_dest    = (uint8_t)((t << 4) | 0U);
        tc->lfo_speed   = 32U;
        tc->lfo_depth   = 0;
        tc->send_split  = 5U;  /* Balanced ECHO / RBOX */
    }

    /* Punchy, clean 16-track Machinedrum / 909 factory kit */
    k->tracks[0].params[0] = 42U; k->tracks[0].params[1] = 68U; k->tracks[0].params[2] = 76U; k->tracks[0].params[3] = 40U; k->tracks[0].vol = 122U; k->tracks[0].params[7] = 0U;  /* BD */
    k->tracks[1].params[0] = 54U; k->tracks[1].params[1] = 52U; k->tracks[1].params[2] = 84U; k->tracks[1].params[3] = 72U; k->tracks[1].vol = 108U; k->tracks[1].params[7] = 18U; /* SD */
    k->tracks[2].params[0] = 88U; k->tracks[2].params[1] = 48U; k->tracks[2].pan = -22; /* HT */
    k->tracks[3].params[0] = 56U; k->tracks[3].params[1] = 54U; /* MT */
    k->tracks[4].params[0] = 30U; k->tracks[4].params[1] = 62U; k->tracks[4].pan = 22;  /* LT */
    k->tracks[5].params[0] = 68U; k->tracks[5].params[1] = 56U; k->tracks[5].params[2] = 46U; k->tracks[5].params[3] = 82U; k->tracks[5].vol = 98U; k->tracks[5].params[7] = 28U;  /* CP */
    k->tracks[6].params[0] = 72U; k->tracks[6].params[1] = 36U; k->tracks[6].vol = 92U; /* RS */
    k->tracks[7].params[0] = 60U; k->tracks[7].params[1] = 46U; k->tracks[7].vol = 84U; /* CB */
    k->tracks[8].flags     = (1U << 1); /* CH choke group 1 */
    k->tracks[9].flags     = (1U << 1); /* OH choke group 1 */
    k->tracks[8].params[0] = 64U; k->tracks[8].params[1] = 26U; k->tracks[8].params[2] = 54U; k->tracks[8].params[3] = 76U; k->tracks[8].vol = 80U; k->tracks[8].params[7] = 8U;  /* CH */
    k->tracks[9].params[0] = 64U; k->tracks[9].params[1] = 68U; k->tracks[9].params[2] = 58U; k->tracks[9].params[3] = 78U; k->tracks[9].vol = 78U; k->tracks[9].params[7] = 16U; /* OH */
    k->tracks[10].params[1] = 38U; k->tracks[10].vol = 76U; /* EFM-HH */
    k->tracks[11].params[0] = 48U; k->tracks[11].params[1] = 44U; k->tracks[11].vol = 88U; k->tracks[11].params[7] = 24U; /* EFM-PERC */
    k->tracks[14].params[0] = 1U; k->tracks[14].params[1] = 64U; k->tracks[14].params[2] = 0U; k->tracks[14].params[3] = 74U; /* E12-SD */
    k->tracks[15].params[0] = 26U; k->tracks[15].params[1] = 66U; k->tracks[15].vol = 96U; k->tracks[15].params[7] = 0U; /* Sub Bass */

    /* Master Bus: Tight clean RHYTHM ECHO + RBOX + unity DYNAMIX */
    k->master.echo_time  = 64U;
    k->master.echo_fb    = 44U;
    k->master.echo_filt  = 78U;
    k->master.echo_lvl   = 26U;
    k->master.rbox_pred  = 12U;
    k->master.rbox_dec   = 56U;
    k->master.rbox_damp  = 68U;
    k->master.rbox_gate  = 18U;
    k->master.rbox_lev   = 20U;
    k->master.dyn_thresh = 60U;
    k->master.dyn_ratio  = 36U;
    k->master.dyn_lo     = 68U;
    k->master.dyn_hi     = 66U;
    k->master.dyn_makeup = 64U;
}

void kit_init_preset(Kit *k, uint8_t preset_id) {
    kit_init_factory(k);
    switch (preset_id & 15U) {
        case 0U: /* K01: FLIM-AFX (Aphex Twin IDM) */
            memcpy(k->name, "K01 FLIM   ", 12);
            k->tracks[0].params[0] = 38U; k->tracks[0].params[1] = 44U;
            k->tracks[0].params[2] = 66U; k->tracks[0].params[3] = 34U;
            k->tracks[0].vol = 112U; k->tracks[0].params[7] = 0U;
            k->tracks[1].params[0] = 62U; k->tracks[1].params[1] = 34U;
            k->tracks[1].params[2] = 88U; k->tracks[1].params[3] = 78U;
            k->tracks[1].vol = 100U; k->tracks[1].params[7] = 16U;
            k->tracks[8].params[0] = 74U; k->tracks[8].params[1] = 20U;
            k->tracks[8].params[2] = 48U; k->tracks[8].params[3] = 86U;
            k->tracks[8].vol = 74U;  k->tracks[8].params[7] = 10U;
            k->tracks[9].params[0] = 74U; k->tracks[9].params[1] = 48U;
            k->tracks[9].vol = 70U;  k->tracks[9].params[7] = 18U;
            k->tracks[12].machine_id = M_GND_SIN;
            k->tracks[12].params[0] = 73U; k->tracks[12].params[1] = 74U;
            k->tracks[12].params[2] = 48U; k->tracks[12].params[3] = 76U;
            k->tracks[12].params[7] = 38U; k->tracks[12].vol = 98U; k->tracks[12].pan = 12;
            k->tracks[12].send_split = 10U;
            k->tracks[13].machine_id = M_GND_SIN;
            k->tracks[13].params[0] = 66U; k->tracks[13].params[1] = 86U;
            k->tracks[13].params[2] = 18U; k->tracks[13].params[3] = 58U;
            k->tracks[13].params[7] = 44U; k->tracks[13].vol = 82U; k->tracks[13].pan = -14;
            k->tracks[13].send_split = 12U;
            k->tracks[15].machine_id = M_GND_SIN;
            k->tracks[15].params[0] = 42U; k->tracks[15].params[1] = 82U;
            k->tracks[15].params[2] = 6U;  k->tracks[15].params[3] = 44U;
            k->tracks[15].params[7] = 0U;  k->tracks[15].vol = 106U;
            k->master.echo_time = 54U; k->master.echo_fb = 38U;
            k->master.echo_filt = 66U; k->master.echo_lvl = 24U;
            k->master.rbox_dec  = 74U; k->master.rbox_damp = 58U;
            k->master.rbox_gate = 0U;  k->master.rbox_lev = 32U;
            break;

        case 1U: /* K02: MD-909 (Detroit / Berlin Techno) */
            memcpy(k->name, "K02 MD-909 ", 12);
            k->tracks[0].params[0] = 44U; k->tracks[0].params[1] = 72U;
            k->tracks[0].params[2] = 82U; k->tracks[0].params[3] = 68U;
            k->tracks[0].params[4] = 28U; /* Warm BD overdrive */
            k->tracks[1].params[0] = 56U; k->tracks[1].params[2] = 94U;
            k->tracks[5].params[2] = 62U; k->tracks[5].params[7] = 40U;
            k->tracks[8].params[2] = 72U; k->tracks[9].params[1] = 74U;
            k->tracks[12].machine_id = M_NFX_UC;
            k->tracks[12].params[0] = 57U; k->tracks[12].params[1] = 48U;
            k->tracks[12].params[2] = 66U; k->tracks[12].params[3] = 68U;
            k->tracks[12].params[7] = 48U;
            k->master.dyn_thresh = 48U; k->master.dyn_ratio = 72U; k->master.dyn_makeup = 76U;
            break;

        case 2U: /* K03: MD-808 (Deep Electro / Miami Bass) */
            memcpy(k->name, "K03 MD-808 ", 12);
            k->tracks[0].params[0] = 30U; k->tracks[0].params[1] = 96U; /* Huge 808 boom */
            k->tracks[0].params[2] = 48U; k->tracks[0].params[3] = 24U;
            k->tracks[1].params[0] = 48U; k->tracks[1].params[1] = 42U;
            k->tracks[1].params[2] = 72U; k->tracks[1].params[3] = 88U;
            k->tracks[7].vol = 104U; k->tracks[7].params[0] = 64U; /* Prominent 808 Cowbell */
            k->tracks[8].params[1] = 18U; k->tracks[8].params[3] = 96U;
            k->tracks[15].machine_id = M_GND_SIN;
            k->tracks[15].params[2] = 36U; k->tracks[15].params[3] = 82U;
            break;

        case 3U: /* K04: X11-CHRD (Dub Techno / Deep Chord Stabs) */
            memcpy(k->name, "K04 DUB-X11", 12);
            k->tracks[0].params[0] = 34U; k->tracks[0].params[1] = 64U; k->tracks[0].params[6] = 44U;
            k->tracks[1].machine_id = M_E12_ROM; k->tracks[1].params[0] = 1U; k->tracks[1].params[7] = 54U;
            k->tracks[12].machine_id = M_NFX_UC; /* Min7 Dub Chord */
            k->tracks[12].params[0] = 54U; k->tracks[12].params[1] = 62U;
            k->tracks[12].params[2] = 70U; k->tracks[12].params[3] = 52U;
            k->tracks[12].params[7] = 86U; k->tracks[12].send_split = 4U;
            k->tracks[13].machine_id = M_NFX_UC; /* Min9 Echo Stab */
            k->tracks[13].params[0] = 61U; k->tracks[13].params[1] = 54U;
            k->tracks[13].params[2] = 120U; k->tracks[13].params[3] = 48U;
            k->tracks[13].params[7] = 90U; k->tracks[13].send_split = 3U;
            k->master.echo_time = 68U; k->master.echo_fb = 88U;
            k->master.echo_filt = 54U; k->master.echo_lvl = 56U;
            k->master.rbox_dec  = 92U; k->master.rbox_lev = 42U;
            break;

        case 4U: /* K05: IND-EFM (Industrial / Warehouse FM) */
            memcpy(k->name, "K05 IND-FM ", 12);
            k->tracks[0].machine_id = M_EFM_BD;
            k->tracks[0].params[0] = 36U; k->tracks[0].params[1] = 78U;
            k->tracks[0].params[2] = 72U; k->tracks[0].params[4] = 64U;
            k->tracks[1].machine_id = M_EFM_SD;
            k->tracks[1].params[2] = 84U; k->tracks[1].params[3] = 92U; k->tracks[1].params[4] = 48U;
            k->tracks[2].machine_id = M_EFM_XT; k->tracks[2].params[2] = 76U;
            k->tracks[3].machine_id = M_EFM_XT; k->tracks[3].params[0] = 48U; k->tracks[3].params[2] = 88U;
            k->tracks[8].machine_id = M_EFM_HH; k->tracks[8].params[2] = 74U;
            k->tracks[12].machine_id = M_EFM_XT; k->tracks[12].params[2] = 96U; k->tracks[12].params[3] = 98U;
            k->master.dyn_thresh = 36U; k->master.dyn_ratio = 96U; k->master.dyn_makeup = 84U;
            break;

        case 5U: /* K06: BCTR-GLC (Glitch / Circuit-Bent Percussion) */
            memcpy(k->name, "K06 GLITCH ", 12);
            for (uint8_t t = 0U; t < 8U; ++t) {
                k->tracks[t].machine_id = M_BCTR;
                k->tracks[t].params[0] = (uint8_t)(24U + t * 14U);
                k->tracks[t].params[1] = (uint8_t)(26U + (t & 3U) * 14U);
                k->tracks[t].params[2] = (uint8_t)(40U + t * 10U);
                k->tracks[t].params[3] = (uint8_t)(30U + t * 12U);
            }
            k->tracks[8].machine_id = M_GND_NS; k->tracks[8].params[2] = 104U;
            k->tracks[12].machine_id = M_BCTR;  k->tracks[12].params[2] = 110U; k->tracks[12].params[3] = 96U;
            k->tracks[13].params[5] = 48U; /* Decim crush */
            k->master.rbox_gate = 72U; k->master.rbox_lev = 36U;
            break;

        case 6U: /* K07: ACID-303 (Acid / Rave Electro) */
            memcpy(k->name, "K07 ACID   ", 12);
            k->tracks[0].params[0] = 40U; k->tracks[0].params[1] = 64U; k->tracks[0].params[4] = 36U;
            k->tracks[12].machine_id = M_NFX_UC; k->tracks[12].params[2] = 40U; k->tracks[12].params[3] = 88U;
            k->tracks[13].machine_id = M_GND_SIN;
            k->tracks[13].params[2] = 36U; k->tracks[13].params[3] = 68U; /* Saw */
            k->tracks[13].params[6] = 32U; k->tracks[13].fltw = 96U;     /* Screaming Acid Resonance! */
            k->tracks[15].machine_id = M_GND_SIN;
            k->tracks[15].params[2] = 42U; k->tracks[15].params[3] = 74U;
            k->tracks[15].params[4] = 42U; k->tracks[15].params[6] = 28U; k->tracks[15].fltw = 104U;
            k->master.echo_time = 48U; k->master.echo_fb = 64U; k->master.echo_lvl = 38U;
            break;

        case 7U: /* K08: AMBI-PAD (Ambient / Pluck / Cinematic) */
            memcpy(k->name, "K08 AMBIENT", 12);
            k->tracks[0].params[0] = 32U; k->tracks[0].params[1] = 78U; k->tracks[0].params[3] = 10U;
            k->tracks[12].machine_id = M_GND_SIN;
            k->tracks[12].params[1] = 112U; k->tracks[12].params[2] = 92U; /* Glass/Choir pad */
            k->tracks[12].params[3] = 68U;  k->tracks[12].params[7] = 76U; k->tracks[12].send_split = 14U;
            k->tracks[13].machine_id = M_PI_KS;
            k->tracks[13].params[1] = 104U; k->tracks[13].params[2] = 36U; k->tracks[13].params[7] = 64U;
            k->tracks[14].machine_id = M_PI_MODAL;
            k->tracks[14].params[1] = 98U;  k->tracks[14].params[7] = 68U;
            k->tracks[15].machine_id = M_GND_SIN;
            k->tracks[15].params[1] = 116U; k->tracks[15].params[2] = 118U; /* Warm Organ sub */
            k->tracks[15].params[3] = 48U;  k->tracks[15].params[7] = 44U;
            k->master.rbox_dec = 114U; k->master.rbox_damp = 42U;
            k->master.rbox_gate = 0U;  k->master.rbox_lev = 68U;
            k->master.echo_time = 96U; k->master.echo_fb = 62U; k->master.echo_lvl = 34U;
            break;

        default: { /* K09..K16: Clean User Kits ready to sculpt & save */
            char nbuf[12] = "K09 USER   ";
            uint8_t num = (uint8_t)((preset_id & 15U) + 1U);
            nbuf[1] = (char)('0' + (num / 10U));
            nbuf[2] = (char)('0' + (num % 10U));
            memcpy(k->name, nbuf, 12);
            break;
        }
    }
}

void kit_manager_init(KitManager *km) {
    memset(km, 0, sizeof(*km));
    kit_init_factory(&km->kit_saved);
    km->kit_live            = km->kit_saved;
    km->kit_audio_shadow[0] = km->kit_saved;
    km->kit_audio_shadow[1] = km->kit_saved;
    km->active_shadow_idx   = 0U;
    km->core1_shadow_ack    = 0U;
}

uint32_t kit_eval_step_params(const KitManager *km, const PLockStore *pl,
                              const Pattern *pat_obj, uint8_t pat, uint8_t trk,
                              uint8_t step, TriggerEvent *ev,
                              uint8_t *lfo_s, int8_t *lfo_d,
                              int8_t *micro_time, uint8_t *cond) {
    const TrackConfig *tc = &km->kit_live.tracks[trk];
    ev->type          = EVT_NOTE_ON;
    ev->track         = trk;
    ev->machine_id    = tc->machine_id;
    memcpy(ev->params, tc->params, 8);
    memset(ev->slide_target, 0, 8);
    ev->slide_blocks  = 0U;
    ev->vol           = tc->vol;
    ev->pan           = tc->pan;
    ev->fltw          = tc->fltw;
    ev->sample_offset = 0U;
    if (!md16_is_ctrl_or_midi(tc->machine_id)) {
        ev->retrig_cnt  = tc->aux[6] & 0x0FU;
        ev->retrig_time = (tc->aux[7] > 0U) ? (uint8_t)(tc->aux[7] & 0x0FU) : 3U;
    } else {
        ev->retrig_cnt  = 0U;
        ev->retrig_time = 4U;
    }
    ev->am_depth_freq = tc->am_depth_freq;
    ev->eq_freq_gain  = tc->eq_freq_gain;
    ev->send_split    = tc->send_split;

    bool accented = pat_obj ? (((pat_obj->accent[trk] >> step) & 1ULL) != 0ULL) : false;
    uint8_t alvl  = pat_obj ? pat_obj->accent_lvl : 64U;
    ev->velocity  = accented ? md16_clamp_u7(96 + ((alvl * 31) >> 7)) : 96U;

    /* 1. Apply P-Locks first (absolute parameter islands) */
    uint32_t pl_mask = plock_apply_step(pl, pat, trk, step, ev,
                                        lfo_s, lfo_d, micro_time, cond);
    ev->pl_mask = (uint8_t)(pl_mask & 0xFFU);

    /* 2. Apply Ctrl-All delta ONLY to un-locked params on un-excluded tracks */
    bool excluded = ((km->kit_live.ctrl_all_mask >> trk) & 1U) != 0U;
    if (!excluded) {
        for (uint8_t p = 0; p < 8U; ++p) {
            if ((pl_mask & (1UL << p)) == 0U) {
                ev->params[p] = md16_clamp_u7((int32_t)ev->params[p] + km->ctrl_all_delta[p]);
            }
        }
    }
    return pl_mask;
}

bool kit_reload_atomic(KitManager *km, TriggerSPSC *tq) {
    uint8_t next = km->active_shadow_idx ^ 1U;
    fm1_hal_dcache_invalidate((void *)&km->core1_shadow_ack, sizeof(km->core1_shadow_ack));
    if (km->core1_shadow_ack == next) {
        km->reload_pending = 1U;
        return false; /* Core 1 still consuming prior shadow; defer */
    }
    MD16_MEM_BARRIER();
    km->kit_audio_shadow[next] = km->kit_saved;
    MD16_MEM_BARRIER();
    fm1_hal_dcache_clean(&km->kit_audio_shadow[next], sizeof(Kit));

    TriggerEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type  = EVT_RELOAD_KIT;
    ev.track = next;
    if (!dsp_spsc_push_trig(tq, &ev)) {
        km->reload_pending = 1U;
        return false;
    }
    /* Commit Core 0 live state ONLY after SPSC push succeeds */
    km->kit_live = km->kit_saved;
    memset(km->ctrl_all_delta, 0, sizeof(km->ctrl_all_delta));
    km->active_shadow_idx = next;
    km->reload_pending    = 0U;
    return true;
}
