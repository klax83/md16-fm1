/**
 * @file ui_views.c
 * @brief MD-16 v3 Boutique 8-Dial Machinedrum 240x240 RGB565 TFT Renderer.
 *
 * Features:
 *  - Zero-allocation 7,680 B strip/sub-rect buffer (0 B extra SRAM)
 *  - Per-dial 54x38 sub-rect blits (4x faster SPI on knob turns)
 *  - Live 68x14 Master Oscilloscope sub-rect in Strip 13
 *  - Smooth 49-point continuous circular arc gauges with glowing tip dot
 *  - Color-coded machine family themes (TRX/EFM/PI/GND/NFX/E12/BCTR)
 *  - Live X.11 P-Lock / Retrig / Conditional Trig readout & Amber SHIFT overlay
 */
#include "ui_views.h"
#include "font5x7.h"
#include <stdio.h>
#include <string.h>

/* Authentic Vintage Elektron Machinedrum SPS-1 UW+ MKII Red Backlit LCD Palette
 * Zero blue channel (B=0) eliminates IPS pink/magenta shift -> true glowing red LCD! */
#define MD_COL_BG       0xD880U /* Authentic Glowing Machinedrum Red LCD (#D81000) */
#define MD_COL_PANEL    0x9040U /* Deep Shaded Red LCD Panel (#900800) */
#define MD_COL_CARD     0xE8E0U /* Bright Glowing Red LCD Card (#E81C00) */
#define MD_COL_FRAME    0x5800U /* Deep Crimson Bezel/Border (#580000) */
#define MD_COL_HILITE   0xF9C1U /* Bright Warm Red-Orange Backlight Flash (#FF3808) */
#define MD_COL_INK      0x0000U /* 100% Pure Jet-Black LCD Liquid-Crystal Ink */
#define MD_COL_DIM      0x0000U /* 100% Pure Jet-Black Secondary LCD Ink */
#define MD_COL_AMBER    0xE8E0U /* Glowing Red LCD Pill */
#define MD_COL_GREEN    0x07E0U /* Electric Lime-Green Active Badge */
#define MD_COL_RED      0xFFE0U /* Warm Amber-Gold Alert / P-Lock / Ctrl-All */
#define MD_COL_CYAN     0x07FFU /* Electric Cyan Accent */
#define MD_COL_MAGENTA  0xD880U /* Machinedrum Red Base */
#define MD_COL_LIME     0xFFFFU /* Crisp Pure White Playhead / Inverted Text */

static const char *const g_trk_names[16] = {
    "KICK","SNAR","HI-T","MD-T","LO-T","CLAP","RIM ","CWBL",
    "CLHH","OPHH","FMHH","FMPR","MODL","PLCK","E12 ","SUB "
};

static const char *const g_mach_names[27] = {
    "TRX-BD","TRX-SD","TRX-CH","TRX-OH","TRX-CP","TRX-TM","TRX-CB","TRX-RS",
    "EFM-BD","EFM-SD","EFM-HH","EFM-PR",
    "PI-MOD","PI-KS ",
    "GND-SN","GND-NS","GND-IM",
    "E12-RM","RAM-RC","RAM-PL",
    "CTR-AL","CTR-8P","CTR-FX","M-MIDI",
    "NFX-UC","EFM-XT","BCTR  "
};

static const char *const g_bank_letters[4] = { "A", "B", "C", "D" };
static const char *const g_tab_names[4]    = { "SYN", "FX ", "RTE", "MST" };

void ui_init(UiState *ui) {
    memset(ui, 0, sizeof(*ui));
    ui->held_step    = 0xFFU;
    ui->dirty_strips = 0x7FFFU;
#ifndef FM1_HOST_TEST
    ui->splash_ticks = 1200U; /* 1.2s Machinedrum SPS-1 UW+ MKII boot intro flash */
#endif
}

void ui_mark_all_dirty(UiState *ui) {
    ui->dirty_strips = 0x7FFFU;
    ui->dirty_dials  = 0U;
}

void ui_toast(UiState *ui, const char *msg, uint16_t ms) {
    if (!ui || !msg) return;
    size_t n = 0U;
    while (msg[n] && n < sizeof(ui->toast_msg) - 1U) {
        ui->toast_msg[n] = msg[n];
        ++n;
    }
    ui->toast_msg[n] = '\0';
    ui->toast_ticks  = ms;
    ui->dirty_strips |= 0x6000U; /* Strips 13..14 for giant 24px toast banner */
}

/* Generic sub-buffer primitives (work for both 240x16 strips and WxH sub-rects!) */
static void buf_fill_rect(uint16_t *buf, int bx, int by, int bw, int bh,
                          int x, int y, int w, int h, uint16_t color) {
    int y0 = y < by ? by : y;
    int y1 = (y + h) > (by + bh) ? (by + bh) : (y + h);
    int x0 = x < bx ? bx : x;
    int x1 = (x + w) > (bx + bw) ? (bx + bw) : (x + w);
    for (int py = y0; py < y1; ++py) {
        uint16_t *row = &buf[(py - by) * bw];
        for (int px = x0; px < x1; ++px) {
            row[px - bx] = color;
        }
    }
}

static void buf_fill_round_rect(uint16_t *buf, int bx, int by, int bw, int bh,
                                int x, int y, int w, int h, uint16_t color) {
    if (w < 4 || h < 4) {
        buf_fill_rect(buf, bx, by, bw, bh, x, y, w, h, color);
        return;
    }
    buf_fill_rect(buf, bx, by, bw, bh, x + 1, y, w - 2, 1, color);
    buf_fill_rect(buf, bx, by, bw, bh, x, y + 1, w, h - 2, color);
    buf_fill_rect(buf, bx, by, bw, bh, x + 1, y + h - 1, w - 2, 1, color);
}

static void buf_draw_frame(uint16_t *buf, int bx, int by, int bw, int bh,
                           int x, int y, int w, int h, int thick, uint16_t color) {
    buf_fill_rect(buf, bx, by, bw, bh, x, y, w, thick, color);
    buf_fill_rect(buf, bx, by, bw, bh, x, y + h - thick, w, thick, color);
    buf_fill_rect(buf, bx, by, bw, bh, x, y, thick, h, color);
    buf_fill_rect(buf, bx, by, bw, bh, x + w - thick, y, thick, h, color);
}

/* Bold stylized LCD text: double-struck horizontal strokes for high readability */
static void buf_draw_text(uint16_t *buf, int bx, int by, int bw, int bh,
                          int x, int y, const char *s, uint16_t color) {
    if (y + 7 <= by || y >= by + bh) return;
    while (*s && x < bx + bw) {
        uint8_t cols[5];
        font5x7_glyph(*s++, cols);
        for (int c = 0; c < 5; ++c) {
            uint8_t bits = cols[c];
            for (int r = 0; r < 7; ++r) {
                if ((bits >> r) & 1U) {
                    int py = y + r;
                    if (py >= by && py < by + bh) {
                        int px0 = x + c;
                        int px1 = px0 + 1;
                        if (px0 >= bx && px0 < bx + bw) buf[(py - by) * bw + (px0 - bx)] = color;
                        if (px1 >= bx && px1 < bx + bw) buf[(py - by) * bw + (px1 - bx)] = color;
                    }
                }
            }
        }
        x += 6;
    }
}

#define buf_draw_text_bold buf_draw_text

/* Giant 2x pixel-scaled LCD font (10x14 px, 12 px pitch) — effortless to read! */
static void buf_draw_text_2x(uint16_t *buf, int bx, int by, int bw, int bh,
                             int x, int y, const char *s, uint16_t color) {
    if (y + 14 <= by || y >= by + bh) return;
    while (*s && x < bx + bw) {
        uint8_t cols[5];
        font5x7_glyph(*s++, cols);
        for (int c = 0; c < 5; ++c) {
            uint8_t bits = cols[c];
            for (int r = 0; r < 7; ++r) {
                if ((bits >> r) & 1U) {
                    int py0 = y + r * 2;
                    int px0 = x + c * 2;
                    for (int dy = 0; dy < 2; ++dy) {
                        int py = py0 + dy;
                        if (py < by || py >= by + bh) continue;
                        uint16_t *rowp = &buf[(py - by) * bw];
                        if (px0 >= bx && px0 < bx + bw) rowp[px0 - bx] = color;
                        if (px0 + 1 >= bx && px0 + 1 < bx + bw) rowp[px0 + 1 - bx] = color;
                    }
                }
            }
        }
        x += 12;
    }
}

/* Compact 2x-tall (5x14 px bold, 7 px pitch) for tight 4-char labels + 3-digit values */
static void buf_draw_text_big(uint16_t *buf, int bx, int by, int bw, int bh,
                              int x, int y, const char *s, uint16_t color) {
    if (y + 14 <= by || y >= by + bh) return;
    while (*s && x < bx + bw) {
        uint8_t cols[5];
        font5x7_glyph(*s++, cols);
        for (int c = 0; c < 5; ++c) {
            uint8_t bits = cols[c];
            for (int r = 0; r < 7; ++r) {
                if ((bits >> r) & 1U) {
                    int py0 = y + r * 2;
                    int px0 = x + c;
                    for (int dy = 0; dy < 2; ++dy) {
                        int py = py0 + dy;
                        if (py < by || py >= by + bh) continue;
                        uint16_t *rowp = &buf[(py - by) * bw];
                        if (px0 >= bx && px0 < bx + bw) rowp[px0 - bx] = color;
                        if (px0 + 1 >= bx && px0 + 1 < bx + bw) rowp[px0 + 1 - bx] = color;
                    }
                }
            }
        }
        x += 7;
    }
}

/* Returns full-word parameter name + 0..127 display value for any of 4 pages x 8 dials */
static void get_dial_info(const Sequencer *seq, uint8_t trk, uint8_t page, uint8_t dial,
                          const char **name_out, uint8_t *val_out, bool *is_plocked) {
    const TrackConfig *tc  = &seq->km->kit_live.tracks[trk & 15U];
    const MasterConfig *m  = &seq->km->kit_live.master;
    const char *full_name  = "PARAM";
    uint8_t val = 0U;
    *is_plocked = false;

    if (page == 0U) {
        if (dial < 4U) {
            val = tc->params[dial];
            switch (tc->machine_id) {
                case M_TRX_BD: { static const char *const l[4] = {"PITCH","DECAY","SWEEP","CLICK"}; full_name = l[dial]; break; }
                case M_TRX_SD: { static const char *const l[4] = {"PITCH","DECAY","SNARE","TONE"};  full_name = l[dial]; break; }
                case M_TRX_CH:
                case M_TRX_OH: { static const char *const l[4] = {"PITCH","DECAY","METAL","HIPASS"};full_name = l[dial]; break; }
                case M_TRX_CP: { static const char *const l[4] = {"TONE","DECAY","SPACE","BURSTS"}; full_name = l[dial]; break; }
                case M_TRX_TOM:{ static const char *const l[4] = {"PITCH","DECAY","BEND","DRIVE"};  full_name = l[dial]; break; }
                case M_TRX_CB:
                case M_TRX_RS: { static const char *const l[4] = {"PITCH","DECAY","DETUNE","TONE"}; full_name = l[dial]; break; }
                case M_EFM_BD:
                case M_EFM_SD:
                case M_EFM_HH:
                case M_EFM_PERC:
                case M_EFM_XT: { static const char *const l[4] = {"PITCH","DECAY","FM MOD","RATIO"};full_name = l[dial]; break; }
                case M_PI_MODAL:{ static const char *const l[4] = {"PITCH","DECAY","INHARM","EXCITE"}; full_name = l[dial]; break; }
                case M_PI_KS:   { static const char *const l[4] = {"PITCH","DECAY","DAMP","PLUCK"}; full_name = l[dial]; break; }
                case M_E12_ROM: { static const char *const l[4] = {"SAMPLE","PITCH","START","DECAY"}; full_name = l[dial]; break; }
                case M_RAM_REC: { static const char *const l[4] = {"LENGTH","GAIN","THRESH","MODE"}; full_name = l[dial]; break; }
                case M_RAM_PLAY:{ static const char *const l[4] = {"PITCH","DECAY","START","END"};  full_name = l[dial]; break; }
                case M_GND_SIN: { static const char *const l[4] = {"PITCH","DECAY","WAVE","FILTER"};full_name = l[dial]; break; }
                case M_NFX_UC:  { static const char *const l[4] = {"PITCH","DECAY","CHORD","DETUNE"}; full_name = l[dial]; break; }
                case M_BCTR:    { static const char *const l[4] = {"PITCH","DECAY","RING","CRUSH"}; full_name = l[dial]; break; }
                default:        { static const char *const l[4] = {"PITCH","DECAY","SHAPE","TONE"}; full_name = l[dial]; break; }
            }
        } else if (dial == 4U) {
            full_name = "RETRIG";
            val = (uint8_t)((tc->aux[6] & 0x0FU) * 8U);
        } else if (dial == 5U) {
            full_name = "R-TIME";
            uint8_t rt = (tc->aux[7] > 0U) ? (uint8_t)(tc->aux[7] & 0x0FU) : 3U;
            val = (uint8_t)(rt * 8U);
        } else {
            static const char *const l[2] = {"FILTER","FX SEND"};
            full_name = l[dial - 6U];
            val = tc->params[dial];
        }
    } else if (page == 1U) {
        if (dial < 4U) {
            static const char *const l[4] = {"DISTORT","CRUSH","FILTER","FX SEND"};
            full_name = l[dial];
            val = tc->params[4U + dial];
        } else if (dial == 4U) {
            full_name = "RESO Q";
            val = tc->fltw;
        } else if (dial == 5U) {
            full_name = "EQ FREQ";
            val = (uint8_t)(((tc->eq_freq_gain >> 4) & 0x0FU) * 8U);
        } else if (dial == 6U) {
            full_name = "EQ GAIN";
            val = (uint8_t)((tc->eq_freq_gain & 0x0FU) * 8U);
        } else {
            full_name = "RINGMOD";
            val = (uint8_t)(((tc->am_depth_freq >> 4) & 0x0FU) * 8U);
        }
    } else if (page == 2U) {
        switch (dial) {
            case 0U: full_name = "VOLUME";  val = tc->vol; break;
            case 1U: full_name = "PAN";     val = (uint8_t)(tc->pan + 64); break;
            case 2U: full_name = "LFO SPD"; val = tc->lfo_speed; break;
            case 3U: full_name = "LFO DPT"; val = (uint8_t)(tc->lfo_depth + 64); break;
            case 4U: full_name = "LFO DST"; val = (uint8_t)((tc->lfo_dest & 0x0FU) * 10U); break;
            case 5U: full_name = "LFO WAV"; val = (uint8_t)(((tc->lfo_shape_mode >> 4) & 0x07U) * 24U); break;
            case 6U: full_name = "FX BAL";  val = (uint8_t)((tc->send_split & 0x0FU) * 8U); break;
            default: full_name = "CHOKE";   val = (uint8_t)(((tc->flags >> 1) & 0x07U) * 32U); break;
        }
    } else {
        switch (dial) {
            case 0U: full_name = "ECHO TM"; val = m->echo_time; break;
            case 1U: full_name = "ECHO FB"; val = m->echo_fb; break;
            case 2U: full_name = "REV DEC"; val = m->rbox_dec; break;
            case 3U: full_name = "REV LVL"; val = m->rbox_lev; break;
            case 4U: full_name = "ECHO FL"; val = m->echo_filt; break;
            case 5U: full_name = "ECHO LV"; val = m->echo_lvl; break;
            case 6U: full_name = "REV DMP"; val = m->rbox_damp; break;
            case 7U: full_name = "REV GAT"; val = m->rbox_gate; break;
            case 8U: full_name = "COMP TH"; val = m->dyn_thresh; break;
            case 9U: full_name = "COMP RT"; val = m->dyn_ratio; break;
            case 10U:full_name = "EQ LOW";  val = m->dyn_lo; break;
            default: full_name = "EQ HIGH"; val = m->dyn_hi; break;
        }
    }

    *name_out = full_name;
    *val_out  = val;
}

/* Big & Bold 114x54 active knob card for KNOB 1..4 in 2x2 grid */
static void render_big_knob_card(uint16_t *buf, int bx, int by, int bw, int bh,
                                 const UiState *ui, const Sequencer *seq, uint8_t slot_0_3) {
    char line[16];
    const TrackConfig *tc = &seq->km->kit_live.tracks[ui->sel_track & 15U];
    uint8_t row  = (ui->knob_page == 3U) ? (uint8_t)(ui->knob_row % 3U) : (ui->knob_row & 1U);
    uint8_t dial = (uint8_t)(row * 4U + (slot_0_3 & 3U));
    int cx = ((slot_0_3 & 1U) == 0U) ? 4 : 122;
    int cy = (slot_0_3 < 2U) ? 56 : 114;
    const int cw = 114;
    const int ch = 54;

    bool mod_red = (ui->held_step != 0xFFU || ui->ctrl_all_on || ui->shift_held);
    const char *lbl = "PARAM";
    uint8_t val = 0U;
    bool is_pl = false;
    get_dial_info(seq, ui->sel_track, ui->knob_page, dial, &lbl, &val, &is_pl);

    if (ui->held_step != 0xFFU && (ui->knob_page == 0U || (ui->knob_page == 1U && row == 0U))) {
        TriggerEvent tmp;
        memset(&tmp, 0, sizeof(tmp));
        memcpy(tmp.params, tc->params, 8);
        tmp.retrig_cnt  = tc->aux[6] & 0x0FU;
        tmp.retrig_time = (tc->aux[7] > 0U) ? (uint8_t)(tc->aux[7] & 0x0FU) : 3U;
        uint32_t pm = plock_apply_step(seq->pl, seq->cur_pat, ui->sel_track, ui->held_step,
                                       &tmp, NULL, NULL, NULL, NULL);
        if (ui->knob_page == 0U && (dial == 4U || dial == 5U)) {
            if ((pm & (1UL << PL_RTRG)) != 0U) {
                val = (uint8_t)(((dial == 4U) ? tmp.retrig_cnt : tmp.retrig_time) * 8U);
                is_pl = true;
            }
        } else {
            uint8_t p_idx = (ui->knob_page == 1U) ? (uint8_t)(4U + (slot_0_3 & 3U)) : dial;
            if ((pm & (1UL << p_idx)) != 0U) {
                val = tmp.params[p_idx];
                is_pl = true;
            }
        }
    }

    /* Card interior & bold 2px pure-black frame (vivid red when P-Locked or Ctrl-All) */
    uint16_t frame_col = (is_pl || mod_red) ? MD_COL_RED : MD_COL_INK;
    buf_fill_round_rect(buf, bx, by, bw, bh, cx, cy, cw, ch, MD_COL_CARD);
    buf_draw_frame(buf, bx, by, bw, bh, cx, cy, cw, ch, 2, frame_col);

    /* Inverted knob number badge ("1".."4") + Giant 14px-tall FULL-WORD parameter name */
    char num_s[2] = { (char)('1' + (slot_0_3 & 3U)), '\0' };
    buf_fill_rect(buf, bx, by, bw, bh, cx + 4, cy + 5, 13, 15, frame_col);
    buf_draw_text_bold(buf, bx, by, bw, bh, cx + 8, cy + 9, num_s, MD_COL_BG);
    buf_draw_text_big(buf, bx, by, bw, bh, cx + 20, cy + 6, lbl, MD_COL_INK);

    /* Giant 14px-tall value readout on top-right */
    if (ui->knob_page == 0U && dial == 4U) {
        uint8_t rc = tc->aux[6] & 0x0FU;
        if (ui->held_step != 0xFFU) {
            TriggerEvent tmp;
            memset(&tmp, 0, sizeof(tmp));
            tmp.retrig_cnt = rc;
            plock_apply_step(seq->pl, seq->cur_pat, ui->sel_track, ui->held_step,
                             &tmp, NULL, NULL, NULL, NULL);
            rc = tmp.retrig_cnt;
        }
        if (rc == 0U) snprintf(line, sizeof(line), "OFF");
        else          snprintf(line, sizeof(line), "x%2u", (unsigned)(rc + 1U));
    } else if (ui->knob_page == 0U && dial == 5U) {
        uint8_t rt = (tc->aux[7] > 0U) ? (uint8_t)(tc->aux[7] & 0x0FU) : 3U;
        if (ui->held_step != 0xFFU) {
            TriggerEvent tmp;
            memset(&tmp, 0, sizeof(tmp));
            tmp.retrig_time = rt;
            plock_apply_step(seq->pl, seq->cur_pat, ui->sel_track, ui->held_step,
                             &tmp, NULL, NULL, NULL, NULL);
            rt = tmp.retrig_time;
        }
        snprintf(line, sizeof(line), "%2uT", (unsigned)rt);
    } else if (ui->knob_page == 0U && dial == 3U && tc->machine_id == M_RAM_REC) {
        snprintf(line, sizeof(line), "%s", (val >= 64U) ? "USB" : "INT");
    } else if (ui->knob_page == 2U && dial == 4U) {
        static const char *const k_ldst[12] = {
            "PTC","DEC","MOD","TON","DST","DCM","FLT","SND","VOL","PAN","FLW","AMD"
        };
        uint8_t dp = tc->lfo_dest & 0x0FU;
        snprintf(line, sizeof(line), "%s", k_ldst[dp < 12U ? dp : 0U]);
    } else if (ui->knob_page == 2U && dial == 5U) {
        static const char *const k_lwav[6] = { "TRI","SAW","SQR","EXP","RMP","S&H" };
        uint8_t sh = (tc->lfo_shape_mode >> 4) & 0x07U;
        snprintf(line, sizeof(line), "%s", k_lwav[sh < 6U ? sh : 0U]);
    } else {
        snprintf(line, sizeof(line), "%3u", (unsigned)val);
    }
    buf_draw_text_big(buf, bx, by, bw, bh, cx + 87, cy + 6, line, is_pl ? MD_COL_RED : MD_COL_INK);

    /* Chunky 18px-tall Elektron horizontal bar meter at bottom of card */
    int bar_x = cx + 6;
    int bar_y = cy + 28;
    int bar_w = 102;
    int bar_h = 18;
    buf_fill_rect(buf, bx, by, bw, bh, bar_x, bar_y, bar_w, bar_h, MD_COL_BG);
    buf_draw_frame(buf, bx, by, bw, bh, bar_x, bar_y, bar_w, bar_h, 2, MD_COL_INK);
    int fill_w = (int)(((uint32_t)val * 94U + 63U) / 127U);
    if (fill_w > 0) {
        buf_fill_rect(buf, bx, by, bw, bh, bar_x + 4, bar_y + 4, fill_w, bar_h - 8,
                      (is_pl || mod_red) ? MD_COL_RED : MD_COL_INK);
    }
}

static void render_scope_into_buf(uint16_t *buf, int bx, int by, int bw, int bh,
                                  const UiState *ui, uint16_t trace_col) {
    /* High-contrast 68x16 amber oscilloscope box with pure black trace */
    buf_fill_rect(buf, bx, by, bw, bh, 124, 220, 68, 16, MD_COL_CARD);
    buf_draw_frame(buf, bx, by, bw, bh, 124, 220, 68, 16, 1, MD_COL_INK);
    if (!ui->scope_buf || !ui->scope_wr) return;
    uint8_t start = *ui->scope_wr;
    int prev_y = 228;
    for (int i = 0; i < 64; ++i) {
        int8_t s = ui->scope_buf[(start + (uint8_t)i) & 63U];
        int py = 228 - ((int)s * 6) / 127;
        if (py < 222) py = 222;
        if (py > 234) py = 234;
        int y0 = (py < prev_y) ? py : prev_y;
        int y1 = (py > prev_y) ? py : prev_y;
        if (i == 0) y0 = y1 = py;
        buf_fill_rect(buf, bx, by, bw, bh, 126 + i, y0, 1, (y1 - y0) + 1, trace_col);
        prev_y = py;
    }
}

static void render_strip_main(UiState *ui, const Sequencer *seq, uint16_t sy) {
    char line[48];
    const TrackConfig *tc = &seq->km->kit_live.tracks[ui->sel_track & 15U];
    const Pattern *pat    = &seq->patterns[seq->cur_pat & 15U];
    uint8_t bank_idx      = ui->active_bank & 3U;

    /* ── Zone 1 (y=0..27, Strips 0..1): Inverted Jet-Black Elektron Header ── */
    if (sy < 32U) {
        buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 0, 240, 28, MD_COL_INK);
        snprintf(line, sizeof(line), "%s%3u.%u %s%02u",
                 seq->playing ? ">" : "#",
                 (unsigned)(seq->global_bpm_x10 / 10U),
                 (unsigned)(seq->global_bpm_x10 % 10U),
                 g_bank_letters[bank_idx],
                 (unsigned)(seq->cur_pat + 1U));
        buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 4, 7, line, MD_COL_BG);

        char kname[10];
        memcpy(kname, seq->km->kit_live.name, 8);
        kname[8] = ui->kit_dirty ? '*' : ' ';
        kname[9] = '\0';
        buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 98, 10, kname, MD_COL_LIME);

        const char *badge = ui->shift_held ? "GLO!" :
                            (ui->ctrl_all_on ? "ALL!" :
                            (ui->live_rec_on ? "LREC" :
                            (ui->pat_mode ? "PAT " :
                            (ui->mute_mode ? "MUTE" :
                            (ui->chromatic_on ? "POLY" :
                            (ui->pad_mode ? "PADS" : "STEP"))))));
        uint16_t bcol = ui->shift_held ? MD_COL_LIME :
                        ((ui->ctrl_all_on || ui->live_rec_on) ? MD_COL_RED : MD_COL_BG);
        buf_fill_round_rect(ui->strip_buf, 0, sy, 240, 16, 174, 3, 62, 22, bcol);
        buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 189, 7, badge, MD_COL_INK);
    }

    /* ── Zone 2 (y=28..53, Strips 1..3): Big Track + Machine + Page/Row Pill ── */
    if (sy >= 16U && sy < 64U) {
        const char *mname = (tc->machine_id < 27U) ? g_mach_names[tc->machine_id] : "CUST  ";
        snprintf(line, sizeof(line), "%02u %s", (unsigned)(ui->sel_track + 1U), mname);
        buf_draw_text_2x(ui->strip_buf, 0, sy, 240, 16, 4, 34, line, MD_COL_INK);

        /* Inverted jet-black active Page + Row badge (e.g. "SYN A-D" / "MST I-L") */
        buf_fill_round_rect(ui->strip_buf, 0, sy, 240, 16, 128, 30, 108, 22, MD_COL_INK);
        static const char *const k_rows[3] = { "A-D", "E-H", "I-L" };
        uint8_t r_idx = (ui->knob_page == 3U) ? (uint8_t)(ui->knob_row % 3U) : (ui->knob_row & 1U);
        snprintf(line, sizeof(line), "%s %s", g_tab_names[ui->knob_page & 3U], k_rows[r_idx]);
        buf_draw_text_2x(ui->strip_buf, 0, sy, 240, 16, 138, 34, line, MD_COL_LIME);
        buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 53, 240, 2, MD_COL_INK);
    }

    /* ── Zone 3 (y=56..169, Strips 3..10): 4 HUGE Active KNOB 1-4 Cards ── */
    if (sy >= 48U && sy < 176U) {
        for (uint8_t s = 0U; s < 4U; ++s) {
            render_big_knob_card(ui->strip_buf, 0, sy, 240, 16, ui, seq, s);
        }
    }

    /* ── Zone 4 (y=172..215, Strips 10..13): Status + Big 16-Step Pads ──── */
    if (sy >= 160U && sy < 224U) {
        if (ui->shift_held) {
            buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 171, 240, 14, MD_COL_RED);
            buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 6, 175, "GLO: KNOB1-4=CTRL-ALL [OP2:EX]", MD_COL_LIME);
        } else if (ui->held_step != 0xFFU) {
            TriggerEvent tmp;
            memset(&tmp, 0, sizeof(tmp));
            int8_t mt = 0;
            uint8_t cond = 0U;
            plock_apply_step(seq->pl, seq->cur_pat, ui->sel_track, ui->held_step,
                             &tmp, NULL, NULL, &mt, &cond);
            buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 171, 240, 14, MD_COL_RED);
            snprintf(line, sizeof(line), "S%02u PLK  RTG:%2u CND:%2u MT:%d",
                     (unsigned)(ui->held_step + 1U), (unsigned)tmp.retrig_cnt,
                     (unsigned)cond, (int)mt);
            buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 4, 175, line, MD_COL_LIME);
        } else {
            if (ui->edit_submode == UI_EDIT_ACCENT) {
                snprintf(line, sizeof(line), "ACCENT GRID  LVL:%3u", (unsigned)pat->accent_lvl);
            } else if (ui->edit_submode == UI_EDIT_SLIDE) {
                snprintf(line, sizeof(line), "SLIDE GRID (PARAM GLIDE)");
            } else if (ui->edit_submode == UI_EDIT_SWING) {
                snprintf(line, sizeof(line), "SWING GRID   AMT:%2u%%", (unsigned)pat->swing_amt);
            } else if (ui->chromatic_on) {
                snprintf(line, sizeof(line), "POLY 10V OCT:%d  LEN:%02u",
                         (int)ui->poly_oct, (unsigned)pat->trk_len[ui->sel_track & 15U]);
            } else if (ui->pat_mode) {
                snprintf(line, sizeof(line), "PAT/CHAIN (%u)  %s01-%s16",
                         (unsigned)seq->chain_len, g_bank_letters[bank_idx], g_bank_letters[bank_idx]);
            } else if (ui->pad_mode) {
                snprintf(line, sizeof(line), "PADS LIVE  LEN:%02u  SW:%2u%%",
                         (unsigned)pat->trk_len[ui->sel_track & 15U], (unsigned)pat->swing_amt);
            } else {
                snprintf(line, sizeof(line), "STP %02u-%02u  LEN:%02u  SW:%2u%%",
                         (unsigned)(ui->step_page * 16U + 1U),
                         (unsigned)(ui->step_page * 16U + 16U),
                         (unsigned)pat->trk_len[ui->sel_track & 15U],
                         (unsigned)pat->swing_amt);
            }
            buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 4, 175, line, MD_COL_INK);
        }

        /* 16 Big Chunky Step Pads (12x22 px each) */
        uint8_t base_s = (uint8_t)((ui->step_page & 3U) * 16U);
        for (uint8_t i = 0U; i < 16U; ++i) {
            uint8_t s  = (uint8_t)(base_s + i);
            bool trig  = ((pat->trig[ui->sel_track] >> s) & 1ULL) != 0ULL;
            bool acc   = ((pat->accent[ui->sel_track] >> s) & 1ULL) != 0ULL;
            bool sld   = ((pat->slide[ui->sel_track] >> s) & 1ULL) != 0ULL;
            bool swg   = ((pat->swing_mask >> s) & 1ULL) != 0ULL;
            bool pl    = ((seq->pl->step_bitmap[seq->cur_pat][ui->sel_track] >> s) & 1ULL) != 0ULL;
            bool now   = seq->playing && (seq->trk_step[ui->sel_track] == s);
            bool active_bit = (ui->edit_submode == UI_EDIT_ACCENT) ? acc :
                              (ui->edit_submode == UI_EDIT_SLIDE)  ? sld :
                              (ui->edit_submode == UI_EDIT_SWING)  ? swg : trig;

            int sx = 4 + (int)i * 14 + (int)(i / 4U) * 2;
            if (now) {
                buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, sx, 188, 12, 22, MD_COL_LIME);
                buf_draw_frame(ui->strip_buf, 0, sy, 240, 16, sx, 188, 12, 22, 2, MD_COL_INK);
            } else if (active_bit) {
                buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, sx, 188, 12, 22, MD_COL_INK);
            } else {
                buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, sx, 188, 12, 22, MD_COL_CARD);
                buf_draw_frame(ui->strip_buf, 0, sy, 240, 16, sx, 188, 12, 22, 1, MD_COL_INK);
            }
            if (acc) buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, sx + 2, 185, 8, 2, MD_COL_INK);
            if (pl)  buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, sx + 1, 211, 6, 3, MD_COL_RED);
            if (sld) buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, sx + 7, 211, 4, 3, MD_COL_INK);
        }
    }

    /* ── Zone 5 (y=216..239, Strips 13..14): VU + Scope OR Giant Toast/GLO ── */
    if (sy >= 208U) {
        buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 216, 240, 2, MD_COL_INK);
        if (ui->shift_held) {
            buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 218, 240, 22, MD_COL_INK);
            buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 4, 220, "GLO+ENV:KIT GLO+HOM:RLD GLO+SAV:FLS", MD_COL_LIME);
            buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 4, 230, "GLO+SEQ:SNG GLO+SEL:LEN GLO+FX:ASW ", MD_COL_BG);
        } else if (ui->toast_ticks > 0U && ui->toast_msg[0] != '\0') {
            buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 218, 240, 22, MD_COL_INK);
            buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 6, 222, ui->toast_msg, MD_COL_LIME);
        } else {
            buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 218, 240, 22, MD_COL_BG);
            for (uint8_t t = 0U; t < 16U; ++t) {
                bool peak = ((ui->vu_peak_mask >> t) & 1U) != 0U;
                bool mut  = ((seq->mute_mask >> t) & 1U) != 0U;
                int vx = 4 + (int)t * 7;
                if (mut) {
                    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, vx, 232, 5, 3, MD_COL_FRAME);
                } else if (peak) {
                    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, vx, 221, 5, 14, MD_COL_INK);
                } else if (t == ui->sel_track) {
                    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, vx, 225, 5, 10, MD_COL_RED);
                } else {
                    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, vx, 229, 5, 6, MD_COL_FRAME);
                }
            }
            render_scope_into_buf(ui->strip_buf, 0, sy, 240, 16, ui, MD_COL_INK);
            snprintf(line, sizeof(line), "B:%s", g_bank_letters[bank_idx]);
            buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 198, 221, line, MD_COL_INK);
        }
    }
}

static void render_strip_matrix(UiState *ui, const Sequencer *seq, uint16_t sy) {
    char line[48];
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 0, 240, 20, MD_COL_PANEL);
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 6, 6, "16-TRK MIXER / MUTE / EXCL", MD_COL_INK);

    for (uint8_t t = 0U; t < 16U; ++t) {
        int col_x = (t < 8U) ? 4 : 122;
        int row_y = 26 + (int)(t & 7U) * 26;
        bool muted = ((seq->mute_mask >> t) & 1U) != 0U;
        bool lk    = ((seq->km->kit_live.ctrl_all_mask >> t) & 1U) != 0U;
        bool vu    = ((ui->vu_peak_mask >> t) & 1U) != 0U;
        buf_fill_round_rect(ui->strip_buf, 0, sy, 240, 16, col_x, row_y, 114, 22,
                            muted ? MD_COL_FRAME : (vu ? MD_COL_GREEN : MD_COL_PANEL));
        snprintf(line, sizeof(line), "%02u %s %s", (unsigned)(t + 1U),
                 g_trk_names[t], lk ? "EX" : (muted ? "MT" : "ON"));
        buf_draw_text(ui->strip_buf, 0, sy, 240, 16, col_x + 4, row_y + 7, line, MD_COL_INK);
    }
}

static void render_strip_master(UiState *ui, const Sequencer *seq, uint16_t sy) {
    char line[48];
    const MasterConfig *m = &seq->km->kit_live.master;
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 0, 240, 20, MD_COL_PANEL);
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 6, 6, "MASTER: ECHO / RBOX / DYN", MD_COL_INK);

    snprintf(line, sizeof(line), "ECHO T:%3u FB:%3u FL:%3u LV:%3u",
             m->echo_time, m->echo_fb, m->echo_filt, m->echo_lvl);
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 8, 40, line, MD_COL_INK);
    snprintf(line, sizeof(line), "RBOX D:%3u DM:%3u GT:%3u LV:%3u",
             m->rbox_dec, m->rbox_damp, m->rbox_gate, m->rbox_lev);
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 8, 80, line, MD_COL_INK);
    snprintf(line, sizeof(line), "DYN  T:%3u RT:%3u LO:%3u MK:%3u",
             m->dyn_thresh, m->dyn_ratio, m->dyn_lo, m->dyn_makeup);
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 8, 120, line, MD_COL_INK);
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 8, 212, "HOME: BACK TO 8-DIAL MAIN", MD_COL_DIM);
}

static void render_strip_song(UiState *ui, const Sequencer *seq, uint16_t sy) {
    char line[48];
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 0, 240, 20, MD_COL_PANEL);
    snprintf(line, sizeof(line), "SONG MODE  ROWS:%02u  %s",
             (unsigned)seq->song_row_count, seq->song_mode_active ? "ACTIVE" : "OFF");
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 6, 6, line, MD_COL_INK);

    uint8_t start = (ui->song_cursor >= 6U) ? (uint8_t)(ui->song_cursor - 5U) : 0U;
    for (uint8_t r = 0U; r < 8U; ++r) {
        uint8_t idx = (uint8_t)(start + r);
        int ry = 28 + (int)r * 22;
        bool cur = (idx == ui->song_cursor);
        bool playing_row = (seq->song_mode_active && idx == seq->song_row_idx);
        buf_fill_round_rect(ui->strip_buf, 0, sy, 240, 16, 4, ry, 232, 19,
                            playing_row ? MD_COL_GREEN : (cur ? MD_COL_AMBER : MD_COL_PANEL));
        if (idx < seq->song_row_count) {
            const SongRow *sr = &seq->song_rows[idx];
            snprintf(line, sizeof(line), "%02u  PAT:%02u  REP:%02u  LEN:%02u",
                     (unsigned)(idx + 1U), (unsigned)(sr->pat_id + 1U),
                     (unsigned)sr->repeats, (unsigned)sr->length);
        } else {
            snprintf(line, sizeof(line), "%02u  -- EMPTY (TAP KEY: ADD)", (unsigned)(idx + 1U));
        }
        buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 8, ry + 6, line, MD_COL_INK);
    }
    buf_draw_text(ui->strip_buf, 0, sy, 240, 16, 6, 220, "SELECT:ROW  01-16:ADD  HOME:EXIT", MD_COL_DIM);
}

static void render_strip_global(UiState *ui, const Sequencer *seq, uint16_t sy) {
    char line[40];
    const Pattern *pat    = &seq->patterns[seq->cur_pat & 15U];
    const MasterConfig *m = &seq->km->kit_live.master;
    uint8_t bank_idx      = ui->active_bank & 3U;
    uint8_t gp            = (uint8_t)(ui->global_page % 3U);

    /* Inverted Jet-Black Big Quick Menu / Master Commands / Tools Header */
    static const char *const k_hdr[3] = { "QUICK 1/3", "MASTER 2/3", "TOOLS 3/3" };
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 0, 240, 28, MD_COL_INK);
    buf_draw_text_2x(ui->strip_buf, 0, sy, 240, 16, 6, 7, k_hdr[gp], MD_COL_LIME);
    snprintf(line, sizeof(line), "%3u.%u", (unsigned)(seq->global_bpm_x10 / 10U),
             (unsigned)(seq->global_bpm_x10 % 10U));
    buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 186, 7, line, MD_COL_BG);

    /* 4 Giant 2x2 Quick-Control Cards (KNOB 1..4) */
    const int cx[4] = { 4, 122, 4, 122 };
    const int cy[4] = { 34, 34, 102, 102 };
    static const char *const k_lbl0[4] = { "KIT", "PATTERN", "STEPS", "BANK" };
    static const char *const k_lbl1[4] = { "SWING %", "ACCENT", "COMP MK", "RANDOM" };
    static const char *const k_lbl2[4] = { "EUCLID", "CLK OUT", "NUDGE", "KIT NAM" };
    const char *const *lbls = (gp == 0U) ? k_lbl0 : ((gp == 1U) ? k_lbl1 : k_lbl2);
    char vals[4][12];
    if (gp == 0U) {
        memcpy(vals[0], seq->km->kit_live.name, 8); vals[0][8] = '\0';
        snprintf(vals[1], sizeof(vals[1]), "%s%02u", g_bank_letters[bank_idx], (unsigned)(seq->cur_pat + 1U));
        snprintf(vals[2], sizeof(vals[2]), "%02u STP", (unsigned)pat->master_len);
        snprintf(vals[3], sizeof(vals[3]), "BANK %s", g_bank_letters[bank_idx]);
    } else if (gp == 1U) {
        snprintf(vals[0], sizeof(vals[0]), "%2u%%", (unsigned)pat->swing_amt);
        snprintf(vals[1], sizeof(vals[1]), "%3u", (unsigned)pat->accent_lvl);
        snprintf(vals[2], sizeof(vals[2]), "%3u", (unsigned)m->dyn_makeup);
        snprintf(vals[3], sizeof(vals[3]), "TRK / PAT");
    } else {
        snprintf(vals[0], sizeof(vals[0]), "%2u / %2u", (unsigned)ui->euclid_hits, (unsigned)pat->trk_len[ui->sel_track & 15U]);
        snprintf(vals[1], sizeof(vals[1]), "%s", ui->midi_clk_out ? "24P ON" : "OFF");
        snprintf(vals[2], sizeof(vals[2]), "-3%% / +3%%");
        memcpy(vals[3], seq->km->kit_live.name, 8); vals[3][8] = '\0';
    }

    for (int i = 0; i < 4; ++i) {
        buf_fill_round_rect(ui->strip_buf, 0, sy, 240, 16, cx[i], cy[i], 114, 62, MD_COL_CARD);
        buf_draw_frame(ui->strip_buf, 0, sy, 240, 16, cx[i], cy[i], 114, 62, 2, MD_COL_INK);
        char ns[2] = { (char)('1' + i), '\0' };
        buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, cx[i] + 5, cy[i] + 5, 14, 15, MD_COL_INK);
        buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, cx[i] + 9, cy[i] + 9, ns, MD_COL_LIME);
        buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, cx[i] + 24, cy[i] + 6, lbls[i], MD_COL_INK);
        buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, cx[i] + 8, cy[i] + 34, vals[i], MD_COL_INK);
    }

    /* Clean Quick-Help Footer */
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 172, 240, 2, MD_COL_INK);
    buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 4, 180, "EDIT:PAGE  REC:TAP BPM  ARP:UNMUTE", MD_COL_INK);
    buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 4, 196, "HOME x2:PANIC  SAVE:KIT  GLO+SAV:FL", MD_COL_INK);
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 214, 240, 26, MD_COL_INK);
    buf_draw_text_2x(ui->strip_buf, 0, sy, 240, 16, 26, 220, "HOME: BACK", MD_COL_LIME);
}

/* Authentic Elektron Machinedrum SPS-1 UW+ MKII Boot Intro Splash (~1.2s) */
static void render_strip_splash(UiState *ui, uint16_t sy) {
    if (ui->splash_ticks > 1080U) {
        /* Phase 1 (120ms): Vintage red LED backlight power-on flash */
        buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 0, 0, 240, 240, MD_COL_HILITE);
        buf_draw_frame(ui->strip_buf, 0, sy, 240, 16, 6, 6, 228, 228, 4, MD_COL_INK);
        return;
    }

    /* Phase 2: Iconic Machinedrum MKII Boot Logo + Sweeping Block Progress Bar */
    buf_draw_frame(ui->strip_buf, 0, sy, 240, 16, 4, 4, 232, 232, 3, MD_COL_INK);
    buf_draw_frame(ui->strip_buf, 0, sy, 240, 16, 9, 9, 222, 222, 1, MD_COL_INK);

    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 14, 16, 212, 22, MD_COL_INK);
    buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 60, 20, "ELEKTRON  MD-16", MD_COL_HILITE);

    /* Giant Inverted MACHINEDRUM Banner */
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 14, 48, 212, 34, MD_COL_INK);
    buf_draw_text_2x(ui->strip_buf, 0, sy, 240, 16, 54, 58, "MACHINEDRUM", MD_COL_HILITE);

    /* SPS-1 UW+ MKII Model Line */
    buf_draw_text_2x(ui->strip_buf, 0, sy, 240, 16, 36, 92, "SPS-1 UW+ MKII", MD_COL_INK);
    buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 18, 114, 204, 2, MD_COL_INK);

    /* OS & Specs */
    buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 46, 124, "OS 1.63  //  MDX X.11", MD_COL_INK);
    buf_draw_text_big(ui->strip_buf, 0, sy, 240, 16, 42, 146, "10V POLY * 16-SLOT ROM", MD_COL_INK);

    /* Authentic 16-Block Horizontal Boot Progress Bar (y=176..196 -> Strips 11..12) */
    buf_draw_frame(ui->strip_buf, 0, sy, 240, 16, 22, 176, 196, 22, 2, MD_COL_INK);
    uint16_t elapsed = (ui->splash_ticks < 1080U) ? (uint16_t)(1080U - ui->splash_ticks) : 0U;
    uint8_t blocks = (uint8_t)((elapsed * 16U) / 1020U);
    if (blocks > 16U) blocks = 16U;
    for (uint8_t i = 0U; i < blocks; ++i) {
        buf_fill_rect(ui->strip_buf, 0, sy, 240, 16, 26 + i * 12, 180, 9, 14, MD_COL_INK);
    }

    buf_draw_text_bold(ui->strip_buf, 0, sy, 240, 16, 44, 208, "BOOTING DSP & USB SAMPLER", MD_COL_INK);
}

/* Ultra-fast sub-rectangle blits: 4x less SPI traffic for knobs & live oscilloscope! */
void ui_render_fast_subrects(UiState *ui, const Sequencer *seq) {
    if (ui->splash_ticks > 0U || ui->view_mode != UI_VIEW_MAIN) {
        ui->dirty_dials = 0U;
        ui->scope_dirty = 0U;
        return;
    }

    /* 1. Single-knob fast sub-rect blit (value 30x16 + bar 102x18 = 2,316 px < 3,840!) */
    if (ui->dirty_dials != 0U) {
        uint8_t row = (ui->knob_page == 3U) ? (uint8_t)(ui->knob_row % 3U) : (ui->knob_row & 1U);
        uint8_t base_d = (uint8_t)(row * 4U);
        for (uint8_t slot = 0U; slot < 4U; ++slot) {
            uint8_t d = (uint8_t)(base_d + slot);
            if (((ui->dirty_dials >> d) & 1U) == 0U) continue;
            int cx = ((slot & 1U) == 0U) ? 4 : 122;
            int cy = (slot < 2U) ? 56 : 114;
            /* Sub-rect A: Big value readout (cx+82, cy+5, 30x16) */
            int vx = cx + 82, vy = cy + 5, vw = 30, vh = 16;
            for (int i = 0; i < vw * vh; ++i) ui->strip_buf[i] = MD_COL_CARD;
            render_big_knob_card(ui->strip_buf, vx, vy, vw, vh, ui, seq, slot);
            fm1_hal_tft_blit_rect((uint16_t)vx, (uint16_t)vy, (uint16_t)vw, (uint16_t)vh, ui->strip_buf);
            /* Sub-rect B: Chunky bar meter (cx+6, cy+28, 102x18) */
            int bx = cx + 6, by = cy + 28, bw = 102, bh = 18;
            for (int i = 0; i < bw * bh; ++i) ui->strip_buf[i] = MD_COL_CARD;
            render_big_knob_card(ui->strip_buf, bx, by, bw, bh, ui, seq, slot);
            fm1_hal_tft_blit_rect((uint16_t)bx, (uint16_t)by, (uint16_t)bw, (uint16_t)bh, ui->strip_buf);
            ui->dirty_dials &= (uint16_t)~(1U << d);
            break;
        }
        /* Clear any stale dirty bits for hidden rows */
        ui->dirty_dials &= (uint16_t)(0x000FU << base_d);
    }

    /* 2. Live 68x16 Master Oscilloscope sub-rect blit (2,176 B!) */
    if (ui->scope_dirty && !ui->shift_held && ui->toast_ticks == 0U &&
        ((ui->dirty_strips >> 13) & 3U) == 0U) {
        render_scope_into_buf(ui->strip_buf, 124, 220, 68, 16, ui, MD_COL_INK);
        fm1_hal_tft_blit_rect(124U, 220U, 68U, 16U, ui->strip_buf);
        ui->scope_dirty = 0U;
    }
}

uint8_t ui_render_dirty_strips_budget(UiState *ui, const Sequencer *seq, uint8_t max_strips) {
    uint8_t rendered = 0U;
    for (uint8_t s = 0U; s < 15U && rendered < max_strips; ++s) {
        if (((ui->dirty_strips >> s) & 1U) == 0U) continue;
        uint16_t sy = (uint16_t)(s * MD16_TFT_STRIP_H);
        for (uint32_t i = 0U; i < MD16_TFT_WIDTH * MD16_TFT_STRIP_H; ++i) {
            ui->strip_buf[i] = MD_COL_BG;
        }
        if (ui->splash_ticks > 0U) {
            render_strip_splash(ui, sy);
        } else if (ui->view_mode == UI_VIEW_MAIN) {
            render_strip_main(ui, seq, sy);
        } else if (ui->view_mode == UI_VIEW_MATRIX) {
            render_strip_matrix(ui, seq, sy);
        } else if (ui->view_mode == UI_VIEW_SONG) {
            render_strip_song(ui, seq, sy);
        } else if (ui->view_mode == UI_VIEW_GLOBAL) {
            render_strip_global(ui, seq, sy);
        } else {
            render_strip_master(ui, seq, sy);
        }
        fm1_hal_tft_blit_strip(sy, MD16_TFT_STRIP_H, ui->strip_buf);
        ui->dirty_strips &= (uint16_t)~(1U << s);
        rendered++;
    }
    return rendered;
}

uint8_t ui_render_dirty_strips(UiState *ui, const Sequencer *seq) {
    return ui_render_dirty_strips_budget(ui, seq, 15U);
}
