/**
 * @file input_map.c
 * @brief MD-16 v2 Machinedrum ergonomics mapped onto the M-VAVE FM-1 hardware controls.
 *
 * Supports all 32 dials (4 pages x 2 half-knob rows A-D / E-H), dedicated
 * SHIFT (FUNCTION) momentary Control-All, Accent/Slide/Swing step editors,
 * full Track & Pattern Copy/Paste/Clear, and 12-TET chromatic play.
 */
#include "input_map.h"
#include "../dsp/dsp_math.h"
#include <string.h>

/* 12-TET MIDI notes for the 16 white keys F3..G5 (key_0_26 + 53) */
static const uint8_t g_white_midi[16] = {
    53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 77, 79
};

static int8_t step_nibble(uint8_t cur, int8_t delta, uint8_t max_v) {
    int32_t step = (delta > 0) ? 1 : -1;
    int32_t nv   = (int32_t)cur + step;
    if (nv < 0) nv = 0;
    if (nv > (int32_t)max_v) nv = (int32_t)max_v;
    return (int8_t)nv;
}

void input_init(InputState *in) {
    memset(in, 0, sizeof(*in));
    in->clipboard_pat_src = 0xFFU;
}

void input_on_white_key(InputState *in, UiState *ui, Sequencer *seq, uint8_t w_idx, bool down) {
    if (w_idx >= 16U) return;

    /* Key release: polyphonic per-key tracking so fast swipes fill EVERY slot! */
    if (!down) {
        if ((in->held_white_mask >> w_idx) & 1U) {
            uint8_t abs_step = in->held_step_num[w_idx] & 63U;
            bool was_plocked = ((in->plock_written_mask >> w_idx) & 1U) != 0U;
            if (!was_plocked && !ui->mute_mode && !ui->chromatic_on &&
                !in->shift_held && !in->pat_held && !in->b2_held && !in->b9_held &&
                ui->edit_submode == UI_EDIT_TRIG) {
                seq->patterns[seq->cur_pat].trig[ui->sel_track] ^= (1ULL << abs_step);
            }
            in->held_white_mask    &= (uint16_t)~(1U << w_idx);
            in->plock_written_mask &= (uint16_t)~(1U << w_idx);
            if (in->held_white_mask == 0U) {
                ui->held_step     = 0xFFU;
                in->plock_written = 0U;
            } else {
                /* Keep held_step pointing at another still-held key */
                for (uint8_t k = 0U; k < 16U; ++k) {
                    if ((in->held_white_mask >> k) & 1U) {
                        ui->held_step = in->held_step_num[k];
                        break;
                    }
                }
            }
            /* Fast partial dirty (step grid + bridge bar only) so swipes never lag! */
            ui->dirty_strips |= 0x1840U;
        }
        return;
    }

    /* 1. Chromatic 12-TET Pitch-Play Mode */
    if (ui->chromatic_on) {
        TriggerEvent ev;
        kit_eval_step_params(seq->km, seq->pl, &seq->patterns[seq->cur_pat],
                             seq->cur_pat, ui->sel_track, 0U, &ev, NULL, NULL, NULL, NULL);
        ev.type = EVT_NOTE_ON;
        int32_t pitch = (int32_t)g_white_midi[w_idx] + (int32_t)ui->poly_oct * 12;
        if (pitch < 12) pitch = 12;
        if (pitch > 120) pitch = 120;
        ev.params[0] = (uint8_t)pitch;
        dsp_spsc_push_trig(seq->tq, &ev);
        ui_mark_all_dirty(ui);
        return;
    }

    /* 2. B2 + W1..16: Toggle Ctrl-All Exclude Lock per track */
    if (in->b2_held) {
        seq->km->kit_live.ctrl_all_mask ^= (uint16_t)(1U << w_idx);
        ui_mark_all_dirty(ui);
        return;
    }

    /* 3. B9 (CLEAR) + W1..16: Clear all P-Locks on step */
    if (in->b9_held) {
        uint8_t abs_step = (uint8_t)(ui->step_page * 16U + w_idx);
        plock_clear_step(seq->pl, seq->cur_pat, ui->sel_track, abs_step);
        ui_toast(ui, "STEP P-LOCKS CLEARED", 900U);
        ui_mark_all_dirty(ui);
        return;
    }

    /* 4. PAT + W1..16: Immediate pattern + linked kit select when stopped; live Chain when playing */
    if (in->pat_held) {
        if (!seq->playing && seq->chain_len == 0U) {
            sequencer_select_pattern_now(seq, w_idx);
        }
        sequencer_chain_push(seq, w_idx, 1U);
        ui_mark_all_dirty(ui);
        return;
    }

    /* 5. SHIFT + W1..16: Solo Track in MUTE mode, else Select Active Track 1..16 */
    if (in->shift_held) {
        if (ui->mute_mode) {
            uint16_t solo_mask = (uint16_t)(~(1U << w_idx));
            seq->mute_mask = (seq->mute_mask == solo_mask) ? 0U : solo_mask;
            ui_toast(ui, seq->mute_mask ? "TRACK SOLO" : "ALL UNMUTED", 800U);
        } else {
            ui->sel_track = w_idx;
        }
        ui_mark_all_dirty(ui);
        return;
    }

    /* 6. MUTE Mode (B1): Toggle track mute */
    if (ui->mute_mode) {
        seq->mute_mask ^= (uint16_t)(1U << w_idx);
        ui_mark_all_dirty(ui);
        return;
    }

    /* 7. Accent / Slide / Swing Sub-Mode Step Toggles */
    uint8_t abs_step = (uint8_t)((ui->step_page & 3U) * 16U + w_idx);
    if (ui->edit_submode == UI_EDIT_ACCENT) {
        seq->patterns[seq->cur_pat].accent[ui->sel_track] ^= (1ULL << abs_step);
        ui->dirty_strips |= 0x1800U;
        return;
    }
    if (ui->edit_submode == UI_EDIT_SLIDE) {
        seq->patterns[seq->cur_pat].slide[ui->sel_track] ^= (1ULL << abs_step);
        ui->dirty_strips |= 0x1800U;
        return;
    }
    if (ui->edit_submode == UI_EDIT_SWING) {
        seq->patterns[seq->cur_pat].swing_mask ^= (1ULL << abs_step);
        ui->dirty_strips |= 0x1800U;
        return;
    }

    /* 8. Normal Step Edit: polyphonic multi-key hold (swipe fills every slot; hold+knob = P-Lock) */
    in->held_white_mask       |= (uint16_t)(1U << w_idx);
    in->plock_written_mask    &= (uint16_t)~(1U << w_idx);
    in->held_step_num[w_idx]   = abs_step;
    ui->held_step              = abs_step;
    in->plock_written          = 0U;
    ui->dirty_strips          |= 0x0040U; /* Bridge bar only -> zero lag during fast swipes! */
}

void input_on_black_key(InputState *in, UiState *ui, Sequencer *seq, uint8_t b_idx, bool down) {
    if (b_idx >= 11U) return;

    switch (b_idx) {
        case 0: /* B1 (OP1): Toggle MUTE Mode, or SHIFT+B1 = Instant UNMUTE ALL! */
            if (down) {
                if (in->shift_held) {
                    seq->mute_mask = 0U;
                    ui_toast(ui, "ALL UNMUTED!", 900U);
                } else {
                    ui->mute_mode ^= 1U;
                    ui->view_mode = ui->mute_mode ? UI_VIEW_MATRIX : UI_VIEW_MAIN;
                }
            }
            break;
        case 1: /* B2: Hold for Ctrl-All Exclude Lock */
            in->b2_held = down ? 1U : 0U;
            if (down) ui->view_mode = UI_VIEW_MATRIX;
            else if (!ui->mute_mode) ui->view_mode = UI_VIEW_MAIN;
            break;
        case 2: case 3: case 4: case 5: /* B3..B6: Step Pages 1..4 */
            if (down) {
                ui->step_page     = (uint8_t)(b_idx - 2U);
                ui->held_step     = 0xFFU;
                in->plock_written = 0U;
            }
            break;
        case 6: /* B7: COPY Track (or SHIFT+B7 = COPY Pattern) */
            if (down) {
                if (in->shift_held) {
                    in->clipboard_pat_src = seq->cur_pat;
                    ui_toast(ui, "PATTERN COPIED", 900U);
                } else {
                    in->clipboard_track       = seq->km->kit_live.tracks[ui->sel_track];
                    memcpy(in->clipboard_params, in->clipboard_track.params, 8);
                    in->clipboard_track_valid = 1U;
                    in->clipboard_step_valid  = 1U;
                    ui_toast(ui, "TRACK COPIED", 900U);
                }
            }
            break;
        case 7: /* B8: PASTE Track (or SHIFT+B8 = PASTE Pattern) */
            if (down) {
                if (in->shift_held && in->clipboard_pat_src < 16U) {
                    if (in->clipboard_pat_src != seq->cur_pat) {
                        seq->patterns[seq->cur_pat] = seq->patterns[in->clipboard_pat_src];
                    }
                    ui_toast(ui, "PATTERN PASTED", 900U);
                } else if (in->clipboard_track_valid) {
                    TrackConfig *dst = &seq->km->kit_live.tracks[ui->sel_track];
                    *dst = in->clipboard_track;
                    for (uint8_t p = 0; p < 8U; ++p) {
                        ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, p, dst->params[p], 0U, 0U };
                        dsp_spsc_push_cmd(seq->pq, &cmd);
                    }
                    ParamCmd cvol = { CMD_SET_PARAM, ui->sel_track, 8U, dst->vol, 0U, 0U };
                    ParamCmd cpan = { CMD_SET_PARAM, ui->sel_track, 9U, (uint8_t)(dst->pan + 64), 0U, 0U };
                    ParamCmd cflt = { CMD_SET_PARAM, ui->sel_track, 10U, dst->fltw, 0U, 0U };
                    dsp_spsc_push_cmd(seq->pq, &cvol);
                    dsp_spsc_push_cmd(seq->pq, &cpan);
                    dsp_spsc_push_cmd(seq->pq, &cflt);
                    ui->kit_dirty = 1U;
                    ui_toast(ui, "TRACK PASTED", 900U);
                }
            }
            break;
        case 8: /* B9: CLEAR modifier (SHIFT+B9 = Clear Track; in SONG = Clear Song) */
            if (down && ui->view_mode == UI_VIEW_SONG) {
                sequencer_song_clear(seq);
                ui->song_cursor = 0U;
                ui_toast(ui, "SONG CLEARED", 900U);
            } else if (down && in->shift_held) {
                seq->patterns[seq->cur_pat].trig[ui->sel_track]   = 0ULL;
                seq->patterns[seq->cur_pat].accent[ui->sel_track] = 0ULL;
                seq->patterns[seq->cur_pat].slide[ui->sel_track]  = 0ULL;
                ui_toast(ui, "TRACK CLEARED", 900U);
            } else {
                in->b9_held = down ? 1U : 0U;
            }
            break;
        case 9: /* B10: CTRL-ALL modifier / latch */
            in->b10_held    = down ? 1U : 0U;
            ui->ctrl_all_on = in->b10_held;
            break;
        case 10: /* B11: RELOAD KIT (bar-quantized, or SHIFT+B11 immediate atomic) */
            if (down) {
                if (in->shift_held) {
                    (void)kit_reload_atomic(seq->km, seq->tq);
                    ui->kit_dirty = 0U;
                    ui_toast(ui, "KIT RELOADED", 900U);
                } else {
                    seq->km->reload_pending = 1U;
                    ui_toast(ui, "RELOAD AT BAR END", 900U);
                }
            }
            break;
        default:
            break;
    }
    ui_mark_all_dirty(ui);
}

void input_on_knob(InputState *in, UiState *ui, Sequencer *seq, uint8_t knob_idx, int8_t delta) {
    if (knob_idx >= 4U || delta == 0) return;

    /* Song View: K1 = Row Repeats (1..64), K2 = Row Length (1..64) */
    if (ui->view_mode == UI_VIEW_SONG && ui->song_cursor < seq->song_row_count) {
        SongRow *sr = &seq->song_rows[ui->song_cursor];
        int32_t step = (delta > 0) ? 1 : -1;
        if (knob_idx == 0U) {
            int32_t nr = (int32_t)sr->repeats + step;
            if (nr < 1) nr = 1;
            if (nr > 64) nr = 64;
            sr->repeats = (uint8_t)nr;
        } else if (knob_idx == 1U) {
            int32_t nl = (int32_t)sr->length + step;
            if (nl < 1) nl = 1;
            if (nl > 64) nl = 64;
            sr->length = (uint8_t)nl;
        }
        ui_mark_all_dirty(ui);
        return;
    }

    /* Global View: K1=Per-Track Polymetric Len, K2=Scale Mult, K3=Swing, K4=Accent */
    if (ui->view_mode == UI_VIEW_GLOBAL) {
        Pattern *pat = &seq->patterns[seq->cur_pat & 15U];
        int32_t step = (delta > 0) ? 1 : -1;
        if (knob_idx == 0U) {
            int32_t nl = (int32_t)pat->trk_len[ui->sel_track & 15U] + step;
            if (nl < 1) nl = 1;
            if (nl > 64) nl = 64;
            pat->trk_len[ui->sel_track & 15U] = (uint8_t)nl;
        } else if (knob_idx == 1U) {
            pat->scale_div = (uint8_t)((pat->scale_div + (delta > 0 ? 1U : 3U)) & 3U);
        } else if (knob_idx == 2U) {
            int32_t sw = (int32_t)pat->swing_amt + step;
            if (sw < 50) sw = 50;
            if (sw > 80) sw = 80;
            pat->swing_amt = (uint8_t)sw;
        } else {
            pat->accent_lvl = md16_clamp_u7((int32_t)pat->accent_lvl + delta);
        }
        ui_mark_all_dirty(ui);
        return;
    }

    uint8_t row  = (ui->knob_page == 3U) ? (uint8_t)(ui->knob_row % 3U) : (ui->knob_row & 1U);
    uint8_t dial = (uint8_t)(row * 4U + knob_idx);
    uint16_t dial_bit = (uint16_t)(1U << dial);
    uint16_t hdr_bit  = ui->kit_dirty ? 0U : 0x0001U; /* Header '*' indicator once */

    /* ── Page 3: MASTER BUS (12 dials across A-D / E-H / I-L + SHIFT: DYN MAKEUP) ── */
    if (ui->knob_page == 3U) {
        MasterConfig *m = &seq->km->kit_live.master;
        uint8_t m_idx = 0U, nv = 0U;
        if (in->shift_held) {
            if (knob_idx == 0U)      { m->dyn_lo     = md16_clamp_u7((int32_t)m->dyn_lo     + delta); m_idx = 10U; nv = m->dyn_lo;     ui_toast(ui, "MST EQ LOW SHELF", 700U); }
            else if (knob_idx == 1U) { m->dyn_hi     = md16_clamp_u7((int32_t)m->dyn_hi     + delta); m_idx = 11U; nv = m->dyn_hi;     ui_toast(ui, "MST EQ HIGH SHELF", 700U); }
            else if (knob_idx == 2U) { m->rbox_gate  = md16_clamp_u7((int32_t)m->rbox_gate  + delta); m_idx = 6U;  nv = m->rbox_gate;  ui_toast(ui, "RBOX GATE", 700U); }
            else                     { m->dyn_makeup = md16_clamp_u7((int32_t)m->dyn_makeup + delta); m_idx = 12U; nv = m->dyn_makeup; ui_toast(ui, "DYNAMIX MAKEUP", 700U); }
            ParamCmd cmd = { CMD_SET_MASTER, 0xFFU, m_idx, nv, 0U, 0U };
            dsp_spsc_push_cmd(seq->pq, &cmd);
            ui->kit_dirty = 1U;
            return;
        }
        switch (dial) {
            case 0U: m->echo_time  = md16_clamp_u7((int32_t)m->echo_time  + delta); m_idx = 0U;  nv = m->echo_time;  break;
            case 1U: m->echo_fb    = md16_clamp_u7((int32_t)m->echo_fb    + delta); m_idx = 1U;  nv = m->echo_fb;    break;
            case 2U: m->rbox_dec   = md16_clamp_u7((int32_t)m->rbox_dec   + delta); m_idx = 4U;  nv = m->rbox_dec;   break;
            case 3U: m->rbox_lev   = md16_clamp_u7((int32_t)m->rbox_lev   + delta); m_idx = 7U;  nv = m->rbox_lev;   break;
            case 4U: m->echo_filt  = md16_clamp_u7((int32_t)m->echo_filt  + delta); m_idx = 2U;  nv = m->echo_filt;  break;
            case 5U: m->echo_lvl   = md16_clamp_u7((int32_t)m->echo_lvl   + delta); m_idx = 3U;  nv = m->echo_lvl;   break;
            case 6U: m->rbox_damp  = md16_clamp_u7((int32_t)m->rbox_damp  + delta); m_idx = 5U;  nv = m->rbox_damp;  break;
            case 7U: m->rbox_gate  = md16_clamp_u7((int32_t)m->rbox_gate  + delta); m_idx = 6U;  nv = m->rbox_gate;  break;
            case 8U: m->dyn_thresh = md16_clamp_u7((int32_t)m->dyn_thresh + delta); m_idx = 8U;  nv = m->dyn_thresh; break;
            case 9U: m->dyn_ratio  = md16_clamp_u7((int32_t)m->dyn_ratio  + delta); m_idx = 9U;  nv = m->dyn_ratio;  break;
            case 10U:m->dyn_lo     = md16_clamp_u7((int32_t)m->dyn_lo     + delta); m_idx = 10U; nv = m->dyn_lo;     break;
            default: m->dyn_hi     = md16_clamp_u7((int32_t)m->dyn_hi     + delta); m_idx = 11U; nv = m->dyn_hi;     break;
        }
        ParamCmd cmd = { CMD_SET_MASTER, 0xFFU, m_idx, nv, 0U, 0U };
        dsp_spsc_push_cmd(seq->pq, &cmd);
        ui->kit_dirty = 1U;
        if (ui->view_mode == UI_VIEW_MAIN) { ui->dirty_dials |= dial_bit; ui->dirty_strips |= hdr_bit; }
        else ui_mark_all_dirty(ui);
        return;
    }

    /* ── Page 2: ROUTING & LFO (8 dials: A-D + E-H) ──────────────────── */
    if (ui->knob_page == 2U) {
        TrackConfig *tc = &seq->km->kit_live.tracks[ui->sel_track];
        switch (dial) {
            case 0U: {
                tc->vol = md16_clamp_u7((int32_t)tc->vol + delta);
                ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, 8U, tc->vol, 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
                break;
            }
            case 1U: {
                int32_t v = (int32_t)tc->pan + delta;
                tc->pan = (int8_t)(v < -64 ? -64 : (v > 63 ? 63 : v));
                ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, 9U, (uint8_t)(tc->pan + 64), 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
                break;
            }
            case 2U: {
                tc->lfo_speed = md16_clamp_u7((int32_t)tc->lfo_speed + delta);
                ParamCmd cmd = { CMD_SET_LFO, ui->sel_track, 0U, tc->lfo_speed, 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
                break;
            }
            case 3U: {
                int32_t v = (int32_t)tc->lfo_depth + delta;
                tc->lfo_depth = (int8_t)(v < -64 ? -64 : (v > 63 ? 63 : v));
                ParamCmd cmd = { CMD_SET_LFO, ui->sel_track, 1U, (uint8_t)(tc->lfo_depth + 64), 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
                break;
            }
            case 4U: {
                if (in->shift_held) {
                    /* SHIFT + E:LDST = Cross-Track LFO Target Track (T01..T16)! */
                    uint8_t dst_t = (uint8_t)step_nibble((tc->lfo_dest >> 4) & 0x0FU, delta, 15U);
                    tc->lfo_dest = (uint8_t)((dst_t << 4) | (tc->lfo_dest & 0x0FU));
                    ui_toast(ui, "LFO CROSS-TRACK", 700U);
                } else {
                    uint8_t dst_p = (uint8_t)step_nibble(tc->lfo_dest & 0x0FU, delta, 11U);
                    tc->lfo_dest = (uint8_t)((tc->lfo_dest & 0xF0U) | dst_p);
                }
                ParamCmd cmd = { CMD_SET_LFO, ui->sel_track, 2U, tc->lfo_dest, 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
                break;
            }
            case 5U: {
                uint8_t shp = (uint8_t)step_nibble((tc->lfo_shape_mode >> 4) & 0x07U, delta, 5U);
                tc->lfo_shape_mode = (uint8_t)((shp << 4) | (tc->lfo_shape_mode & 0x0FU));
                ParamCmd cmd = { CMD_SET_LFO, ui->sel_track, 3U, tc->lfo_shape_mode, 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
                break;
            }
            case 6U: {
                uint8_t spl = (uint8_t)step_nibble(tc->send_split & 0x0FU, delta, 15U);
                tc->send_split = (uint8_t)((tc->send_split & 0xF0U) | spl);
                ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, 13U, tc->send_split, 0U, 0U };
                dsp_spsc_push_cmd(seq->pq, &cmd);
                break;
            }
            default: {
                uint8_t grp = (uint8_t)step_nibble((tc->flags >> 1) & 0x07U, delta, 3U);
                tc->flags = (uint8_t)((tc->flags & ~(0x07U << 1)) | (grp << 1));
                break;
            }
        }
        ui->kit_dirty = 1U;
        ui->dirty_dials  |= dial_bit;
        ui->dirty_strips |= hdr_bit;
        return;
    }

    /* ── Page 1 Row 2 (E-H): Extended Track FX (FLTW / EQ-F / EQ-G / AM-D) ── */
    if (ui->knob_page == 1U && row == 1U) {
        TrackConfig *tc = &seq->km->kit_live.tracks[ui->sel_track];
        if (knob_idx == 0U) {
            tc->fltw = md16_clamp_u7((int32_t)tc->fltw + delta);
            ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, 10U, tc->fltw, 0U, 0U };
            dsp_spsc_push_cmd(seq->pq, &cmd);
        } else if (knob_idx == 1U) {
            uint8_t eqf = (uint8_t)step_nibble((tc->eq_freq_gain >> 4) & 0x0FU, delta, 15U);
            tc->eq_freq_gain = (uint8_t)((eqf << 4) | (tc->eq_freq_gain & 0x0FU));
            ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, 12U, tc->eq_freq_gain, 0U, 0U };
            dsp_spsc_push_cmd(seq->pq, &cmd);
        } else if (knob_idx == 2U) {
            uint8_t eqg = (uint8_t)step_nibble(tc->eq_freq_gain & 0x0FU, delta, 15U);
            tc->eq_freq_gain = (uint8_t)((tc->eq_freq_gain & 0xF0U) | eqg);
            ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, 12U, tc->eq_freq_gain, 0U, 0U };
            dsp_spsc_push_cmd(seq->pq, &cmd);
        } else {
            if (in->shift_held) {
                /* SHIFT + H:AM-D = AM Ring-Mod Frequency (0..15)! */
                uint8_t amf = (uint8_t)step_nibble(tc->am_depth_freq & 0x0FU, delta, 15U);
                tc->am_depth_freq = (uint8_t)((tc->am_depth_freq & 0xF0U) | amf);
                ui_toast(ui, "AM RING-MOD FREQ", 700U);
            } else {
                uint8_t amd = (uint8_t)step_nibble((tc->am_depth_freq >> 4) & 0x0FU, delta, 15U);
                tc->am_depth_freq = (uint8_t)((amd << 4) | (tc->am_depth_freq & 0x0FU));
            }
            ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, 11U, tc->am_depth_freq, 0U, 0U };
            dsp_spsc_push_cmd(seq->pq, &cmd);
        }
        ui->kit_dirty = 1U;
        ui->dirty_dials  |= dial_bit;
        ui->dirty_strips |= hdr_bit;
        return;
    }

    /* ── Page 0 Row 2 (E=RTRG, F=RTIM): Track-wide OR Held-Step P-Lock Retrigs! ── */
    if (ui->knob_page == 0U && row == 1U && knob_idx < 2U) {
        TrackConfig *tc = &seq->km->kit_live.tracks[ui->sel_track];
        if (ui->held_step != 0xFFU) {
            uint16_t mask = in->held_white_mask;
            if (mask == 0U) mask = (uint16_t)(1U << (ui->held_step & 0x0FU));
            for (uint8_t k = 0U; k < 16U; ++k) {
                if (((mask >> k) & 1U) == 0U) continue;
                uint8_t stp = (in->held_white_mask != 0U) ? (in->held_step_num[k] & 63U) : ui->held_step;
                TriggerEvent tmp;
                memset(&tmp, 0, sizeof(tmp));
                tmp.retrig_cnt  = tc->aux[6] & 0x0FU;
                tmp.retrig_time = (tc->aux[7] > 0U) ? (uint8_t)(tc->aux[7] & 0x0FU) : 3U;
                plock_apply_step(seq->pl, seq->cur_pat, ui->sel_track, stp,
                                 &tmp, NULL, NULL, NULL, NULL);
                uint8_t rc = tmp.retrig_cnt & 0x0FU;
                uint8_t rt = (tmp.retrig_time > 0U) ? (uint8_t)((tmp.retrig_time - 1U) & 0x0FU) : 2U;
                if (knob_idx == 0U) rc = (uint8_t)step_nibble(rc, delta, 15U);
                else                rt = (uint8_t)step_nibble(rt, delta, 15U);
                plock_set(seq->pl, seq->cur_pat, ui->sel_track, stp,
                          PL_RTRG, (uint8_t)((rc << 4) | rt));
                seq->patterns[seq->cur_pat].trig[ui->sel_track] |= (1ULL << stp);
                in->plock_written_mask |= (uint16_t)(1U << k);
            }
            in->plock_written = 1U;
            ui->dirty_dials  |= dial_bit;
            ui->dirty_strips |= 0x0040U;
            return;
        }
        if (knob_idx == 0U) {
            tc->aux[6] = (uint8_t)step_nibble(tc->aux[6] & 0x0FU, delta, 15U);
        } else {
            uint8_t cur_rt = (tc->aux[7] > 0U) ? (uint8_t)(tc->aux[7] & 0x0FU) : 3U;
            uint8_t nrt = (uint8_t)step_nibble(cur_rt, delta, 15U);
            if (nrt < 1U) nrt = 1U;
            tc->aux[7] = nrt;
        }
        ui->kit_dirty = 1U;
        ui->dirty_dials  |= dial_bit;
        ui->dirty_strips |= hdr_bit;
        return;
    }

    /* ── Page 0 (params[0..7]) & Page 1 Row 1 (params[4..7]) ─────────── */
    uint8_t p_idx = (ui->knob_page == 1U) ? (uint8_t)(4U + knob_idx) : dial;

    /* 1. Hold Step(s) + Turn Knob = Relative P-Lock edit (supports multi-step hold!) */
    if (ui->held_step != 0xFFU) {
        TrackConfig *tc = &seq->km->kit_live.tracks[ui->sel_track];
        uint16_t mask = in->held_white_mask;
        if (mask == 0U) mask = (uint16_t)(1U << (ui->held_step & 0x0FU));
        for (uint8_t k = 0U; k < 16U; ++k) {
            if (((mask >> k) & 1U) == 0U) continue;
            uint8_t stp = (in->held_white_mask != 0U) ? (in->held_step_num[k] & 63U) : ui->held_step;
            TriggerEvent tmp;
            memset(&tmp, 0, sizeof(tmp));
            memcpy(tmp.params, tc->params, 8);
            plock_apply_step(seq->pl, seq->cur_pat, ui->sel_track, stp,
                             &tmp, NULL, NULL, NULL, NULL);
            uint8_t nv = md16_clamp_u7((int32_t)tmp.params[p_idx] + delta);
            plock_set(seq->pl, seq->cur_pat, ui->sel_track, stp, p_idx, nv);
            seq->patterns[seq->cur_pat].trig[ui->sel_track] |= (1ULL << stp);
            in->plock_written_mask |= (uint16_t)(1U << k);
        }
        if (in->plock_written) {
            ui->dirty_dials |= dial_bit;
        } else {
            ui->dirty_strips |= (uint16_t)((row == 0U ? 0x003CU : 0x0780U) | 0x1800U);
        }
        in->plock_written = 1U;
        return;
    }

    /* 2. SHIFT (FUNCTION) + Knob OR B10 / CTRL-ALL = Machinedrum Control-All! */
    if (in->shift_held || in->b10_held || ui->ctrl_all_on) {
        int32_t nd = (int32_t)seq->km->ctrl_all_delta[p_idx] + delta;
        if (nd < -127) nd = -127;
        if (nd >  127) nd =  127;
        seq->km->ctrl_all_delta[p_idx] = (int8_t)nd;
        ParamCmd cmd = { CMD_CTRL_DELTA, 0xFFU, p_idx, (uint8_t)(int8_t)nd, 0U, 0U };
        dsp_spsc_push_cmd(seq->pq, &cmd);
        ui->kit_dirty = 1U;
        ui->dirty_dials  |= dial_bit;
        ui->dirty_strips |= hdr_bit;
        return;
    }

    /* 3. Standard single-track parameter edit */
    TrackConfig *tc = &seq->km->kit_live.tracks[ui->sel_track];
    tc->params[p_idx] = md16_clamp_u7((int32_t)tc->params[p_idx] + delta);
    ParamCmd cmd = { CMD_SET_PARAM, ui->sel_track, p_idx, tc->params[p_idx], 0U, 0U };
    dsp_spsc_push_cmd(seq->pq, &cmd);
    ui->kit_dirty = 1U;
    ui->dirty_dials  |= dial_bit;
    ui->dirty_strips |= hdr_bit;
}

void input_on_button(InputState *in, UiState *ui, Sequencer *seq, PanelButton btn, bool down) {
    switch (btn) {
        case BTN_SHIFT:
            in->shift_held = down ? 1U : 0U;
            ui->shift_held = in->shift_held;
            break;
        case BTN_PAT:
            in->pat_held = down ? 1U : 0U;
            if (down) sequencer_chain_clear(seq);
            break;
        case BTN_PLAY:
            if (down) {
                if (seq->playing) sequencer_stop(seq);
                else              sequencer_start(seq);
            }
            break;
        case BTN_REC:
            in->rec_held = down ? 1U : 0U;
            if (down && in->shift_held) {
                ui->chromatic_on ^= 1U;
            }
            break;
        case BTN_EDIT:
        case BTN_WHEEL:
            if (down) {
                ui->knob_page = (uint8_t)((ui->knob_page + 1U) & 3U);
                ui->view_mode = (ui->knob_page == 3U) ? UI_VIEW_MASTER : UI_VIEW_MAIN;
            }
            break;
        case BTN_OCT_M:
            if (down && in->shift_held) {
                sequencer_rotate_track(seq, seq->cur_pat, ui->sel_track, -1);
            }
            break;
        case BTN_OCT_P:
            if (down && in->shift_held) {
                sequencer_rotate_track(seq, seq->cur_pat, ui->sel_track, +1);
            }
            break;
    }
    ui_mark_all_dirty(ui);
}
