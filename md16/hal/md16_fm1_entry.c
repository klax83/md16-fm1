/**
 * @file md16_fm1_entry.c
 * @brief M-VAVE FM-1 hardware integration glue for m-vave/fm1_open.
 *
 * Bridges fm1_open's 128-frame Q23 audio ISR (`app/board/audio.c`) and
 * 27-key / 7-encoder / 14-button panel (`fm1_controls_read`) into Md16App.
 *
 * Integration into fm1_open/app/board/audio.c:
 *   Replace `fm1_engine_render(rendered, FM1_BLOCK_FRAMES)` with
 *   `md16_fm1_render_q23(rendered);`
 */
#include "../app_main.h"
#include "../dsp/dsp_math.h"

#if !defined(FM1_HOST_TEST) && !defined(__EMSCRIPTEN__)
#include "fm1.h"
#include <string.h>
extern unsigned groove_master_update(uint16_t knob);
int snprintf(char *dst, size_t cap, const char *fmt, ...);

/* Official m-vave/fm1_open physical panel button bit indices (screen.c:127) */
enum {
    FM1_BTN_OCT_DOWN = 0,
    FM1_BTN_OCT_UP   = 1,
    FM1_BTN_FX       = 2,
    FM1_BTN_SCL      = 3,
    FM1_BTN_ENV      = 4,
    FM1_BTN_LFO      = 5,
    FM1_BTN_EDIT     = 6,
    FM1_BTN_GLO      = 7,
    FM1_BTN_HOME     = 8,
    FM1_BTN_SAVE     = 9,
    FM1_BTN_ARP      = 10,
    FM1_BTN_SEQ      = 11,
    FM1_BTN_PLAY     = 12,
    FM1_BTN_REC      = 13
};

static Md16App g_md16;
static volatile uint8_t g_md16_ready = 0U;
static uint32_t g_prev_keys    = 0U;
static uint32_t g_prev_buttons = 0U;
static uint16_t g_prev_step_leds = 0xFFFFU;
static uint16_t g_prev_btn_leds  = 0xFFFFU;
static int8_t   g_poly_oct       = 0;

/* ── Two-Way Companion App SysEx Ring Queue (USB-MIDI & BLE-MIDI) ────────── */
#define MD16_SX_Q_CAP    32U
#define MD16_SX_MAX      80U
#define MD16_ROM_BASE    0x48000U  /* 224 KB free tail after 288 KB A/B banks */
#define MD16_ROM_SLOT_SZ 12288U    /* 3 x 4 KB sectors = exact uw_buf size (0.56s @ 22.05 kHz) */
#define MD16_ROM_DIR_OFF 0x78000U  /* 4 KB directory sector (magic + 16 x uint16_t lengths) */
#define MD16_ROM_MAGIC   0x4D524F4DU

typedef struct {
    uint8_t port;
    uint8_t len;
    uint8_t data[MD16_SX_MAX];
} Md16SysexCmd;
static Md16SysexCmd g_sx_q[MD16_SX_Q_CAP];
static volatile uint8_t g_sx_wr = 0U;
static volatile uint8_t g_sx_rd = 0U;
static uint8_t  g_sx_last_port = FM1_MIDI_USB;
static uint8_t  g_sx_connected = 0U;
static uint32_t g_sx_prev_sig  = 0xFFFFFFFFU;
static uint8_t  g_bt_init_stage = 2U; /* 2=configure BT, 1=set BLE Peripheral, 0=done */
static uint8_t  g_rom_slot     = 0U;
static uint16_t g_rom_wr_pos   = 0U;
static uint32_t g_last_home_ms = 0U;
static uint32_t g_last_tap_ms  = 0U;
static uint32_t g_rand_seed    = 0xA511E9B3U;
static uint32_t g_clk_last_ms  = 0U;
static uint32_t g_clk_acc_us   = 0U;
static uint8_t  g_clk_was_play = 0U;
static uint32_t g_nudge_until  = 0U;
static uint16_t g_nudge_base   = 0U;
static uint8_t  g_kname_idx    = 0U;

static void md16_euclidean_track(uint8_t trk, uint8_t hits) {
    trk &= 15U;
    Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
    uint8_t len = pat->trk_len[trk] ? pat->trk_len[trk] : 16U;
    if (len > 64U) len = 64U;
    if (hits > len) hits = len;
    uint64_t mask = 0ULL;
    if (hits > 0U) {
        for (uint8_t s = 0U; s < len; ++s) {
            if ((((uint32_t)s * (uint32_t)hits) % (uint32_t)len) < (uint32_t)hits) {
                mask |= (1ULL << s);
            }
        }
    }
    pat->trig[trk] = mask;
    g_md16.ui.euclid_hits = hits;
    ui_mark_all_dirty(&g_md16.ui);
}

static uint32_t md16_rand_u32(void) {
    uint32_t x = g_rand_seed ^ fm1_hal_millis();
    if (x == 0U) x = 0x9E3779B9U;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rand_seed = x;
    return x;
}

static void md16_trigger_panic(void) {
    TriggerEvent pev;
    memset(&pev, 0, sizeof(pev));
    pev.type = EVT_PANIC;
    (void)dsp_spsc_push_trig(&g_md16.trig_q, &pev);
    ui_toast(&g_md16.ui, "ALL NOTES OFF!", 900U);
}

static void md16_randomize_track(uint8_t trk) {
    trk &= 15U;
    Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
    TrackConfig *tc = &g_md16.km.kit_live.tracks[trk];
    uint8_t len = pat->trk_len[trk] ? pat->trk_len[trk] : 16U;
    uint64_t mask = 0ULL;
    for (uint8_t s = 0U; s < len && s < 64U; ++s) {
        uint32_t r = md16_rand_u32();
        /* Musical density: downbeats more likely, offbeats ~22% */
        uint32_t thresh = ((s & 3U) == 0U) ? 55U : 22U;
        if ((r % 100U) < thresh) mask |= (1ULL << s);
    }
    pat->trig[trk] = mask;
    /* Slightly randomize pitch/decay/timbre within musical range */
    tc->params[0] = (uint8_t)(28U + (md16_rand_u32() % 72U));
    tc->params[1] = (uint8_t)(24U + (md16_rand_u32() % 80U));
    tc->params[2] = (uint8_t)(md16_rand_u32() % 110U);
    tc->params[3] = (uint8_t)(20U + (md16_rand_u32() % 95U));
    for (uint8_t p = 0U; p < 4U; ++p) {
        ParamCmd pc = { CMD_SET_PARAM, trk, p, tc->params[p], 0U, 0U };
        (void)dsp_spsc_push_cmd(&g_md16.param_q, &pc);
    }
    g_md16.ui.kit_dirty = 1U;
    ui_toast(&g_md16.ui, "TRACK RANDOMIZED!", 900U);
    ui_mark_all_dirty(&g_md16.ui);
}

static void md16_randomize_pattern(void) {
    Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
    uint8_t len = pat->master_len ? pat->master_len : 16U;
    for (uint8_t t = 0U; t < 16U; ++t) pat->trig[t] = 0ULL;
    for (uint8_t s = 0U; s < len && s < 64U; ++s) {
        if ((s & 3U) == 0U && (md16_rand_u32() % 100U) < 80U) pat->trig[0] |= (1ULL << s); /* Kick */
        if ((s & 7U) == 4U && (md16_rand_u32() % 100U) < 85U) pat->trig[1] |= (1ULL << s); /* Snare */
        if ((s & 1U) == 0U && (md16_rand_u32() % 100U) < 70U) pat->trig[8] |= (1ULL << s); /* CH */
        if ((s & 3U) == 2U && (md16_rand_u32() % 100U) < 35U) pat->trig[9] |= (1ULL << s); /* OH */
        if ((md16_rand_u32() % 100U) < 16U) pat->trig[2 + (md16_rand_u32() % 6U)] |= (1ULL << s);
        if ((md16_rand_u32() % 100U) < 18U) pat->trig[12 + (md16_rand_u32() % 4U)] |= (1ULL << s);
    }
    ui_toast(&g_md16.ui, "PATTERN RANDOMIZED!", 1000U);
    ui_mark_all_dirty(&g_md16.ui);
}

typedef struct {
    uint32_t magic;
    uint16_t slot_len[16];
} Md16RomDir;

static bool md16_rom_save_slot(uint8_t slot, uint16_t len) {
    slot &= 15U;
    if (len == 0U || len > MD16_ROM_SLOT_SZ) return false;
    uint32_t off = MD16_ROM_BASE + (uint32_t)slot * MD16_ROM_SLOT_SZ;
    if (off + MD16_ROM_SLOT_SZ > fm1_hal_flash_size()) return false;
    if (MD16_ROM_DIR_OFF + 4096U > fm1_hal_flash_size()) return false;

    /* 1. Engage Core 1 XIP mute guard (matches bank_flash_save) before SPI Flash erase/write */
    ParamCmd mute = { CMD_XIP_MUTE, 0xFFU, 0U, 1U, 0U, 0U };
    uint32_t t0 = fm1_hal_millis();
    while (!dsp_spsc_push_cmd(&g_md16.param_q, &mute)) {
        if ((uint32_t)(fm1_hal_millis() - t0) > 20U) break;
        MD16_MEM_BARRIER();
    }
    t0 = fm1_hal_millis();
    while (!g_md16.dsp.shared.xip_muted_ack && (uint32_t)(fm1_hal_millis() - t0) <= 20U) {
        fm1_hal_dcache_invalidate((void *)&g_md16.dsp.shared.xip_muted_ack, sizeof(g_md16.dsp.shared.xip_muted_ack));
        MD16_MEM_BARRIER();
    }

    /* 2. Erase & write 3 x 4 KB sectors in 256-byte pages */
    bool ok = true;
    for (uint32_t s = 0U; s < 3U && ok; ++s) {
        ok = fm1_hal_flash_erase_sector(off + s * 4096U);
    }
    for (uint32_t p = 0U; p < (uint32_t)len && ok; p += 256U) {
        size_t chunk = ((uint32_t)len - p > 256U) ? 256U : ((uint32_t)len - p);
        ok = fm1_hal_flash_write_page(off + p, g_md16.dsp.shared.uw_buf + p, chunk);
    }

    /* 3. Update 4 KB directory sector */
    if (ok) {
        Md16RomDir dir;
        if (!fm1_hal_flash_read(MD16_ROM_DIR_OFF, &dir, sizeof(dir)) || dir.magic != MD16_ROM_MAGIC) {
            memset(&dir, 0, sizeof(dir));
            dir.magic = MD16_ROM_MAGIC;
        }
        dir.slot_len[slot] = len;
        ok = fm1_hal_flash_erase_sector(MD16_ROM_DIR_OFF) &&
             fm1_hal_flash_write_page(MD16_ROM_DIR_OFF, &dir, sizeof(dir));
    }

    /* 4. Release Core 1 XIP mute guard */
    ParamCmd unmute = { CMD_XIP_MUTE, 0xFFU, 0U, 0U, 0U, 0U };
    t0 = fm1_hal_millis();
    while (!dsp_spsc_push_cmd(&g_md16.param_q, &unmute)) {
        if ((uint32_t)(fm1_hal_millis() - t0) > 20U) break;
        MD16_MEM_BARRIER();
    }
    t0 = fm1_hal_millis();
    while (g_md16.dsp.shared.xip_muted_ack && (uint32_t)(fm1_hal_millis() - t0) <= 20U) {
        fm1_hal_dcache_invalidate((void *)&g_md16.dsp.shared.xip_muted_ack, sizeof(g_md16.dsp.shared.xip_muted_ack));
        MD16_MEM_BARRIER();
    }
    return ok;
}

static bool md16_rom_load_slot(uint8_t slot) {
    slot &= 15U;
    Md16RomDir dir;
    if (!fm1_hal_flash_read(MD16_ROM_DIR_OFF, &dir, sizeof(dir)) || dir.magic != MD16_ROM_MAGIC) return false;
    uint16_t len = dir.slot_len[slot];
    if (len == 0U || len > MD16_ROM_SLOT_SZ) return false;
    uint32_t off = MD16_ROM_BASE + (uint32_t)slot * MD16_ROM_SLOT_SZ;
    if (!fm1_hal_flash_read(off, g_md16.dsp.shared.uw_buf, len)) return false;
    g_md16.dsp.shared.uw_rec.valid_len = len;
    return true;
}

static void md16_sx_send(uint8_t port, const uint8_t *buf, size_t len) {
    if (len == 0U || len > 128U) return;
    if (fm1_midi_send_port(port, buf, len) != 0) {
        (void)fm1_midi_send(buf, len);
    }
}

/* Live physical button/key/mode state -> powers Zsh-style autocomplete on Big Screen */
static void md16_sx_send_panel(uint8_t port, uint32_t btns) {
    uint8_t held_bkey = 0x7FU;
    if (g_md16.input.b2_held) held_bkey = 1U;
    else if (g_md16.input.b9_held) held_bkey = 8U;
    else if (g_md16.input.b10_held) held_bkey = 9U;
    uint8_t mode_b = (uint8_t)(
        ((g_md16.ui.pad_mode & 1U) << 0) |
        ((g_md16.ui.chromatic_on & 1U) << 1) |
        ((g_md16.ui.pat_mode & 1U) << 2) |
        ((g_md16.ui.mute_mode & 1U) << 3) |
        ((g_md16.seq.song_mode_active & 1U) << 4) |
        ((g_md16.ui.live_rec_on & 1U) << 5) |
        ((g_md16.ui.ctrl_all_on & 1U) << 6)
    );
    uint8_t page_b = (uint8_t)(
        ((g_md16.ui.knob_page & 3U) << 0) |
        ((g_md16.ui.knob_row & 1U) << 2) |
        ((g_md16.ui.view_mode & 7U) << 3)
    );
    uint8_t m[12];
    m[0]  = 0xF0U; m[1] = 0x7DU; m[2] = 0x4DU; m[3] = 0x44U; m[4] = 0x13U;
    m[5]  = (uint8_t)(btns & 0x7FU);
    m[6]  = (uint8_t)((btns >> 7) & 0x7FU);
    m[7]  = (g_md16.ui.held_step < 64U) ? g_md16.ui.held_step : 0x7FU;
    m[8]  = held_bkey;
    m[9]  = mode_b;
    m[10] = page_b;
    m[11] = 0xF7U;
    md16_sx_send(port, m, sizeof(m));
}

static void md16_sx_send_global(uint8_t port) {
    uint8_t m[32];
    uint16_t bpm = g_md16.seq.global_bpm_x10;
    uint16_t mut = g_md16.seq.mute_mask;
    size_t n = 0U;
    m[n++] = 0xF0U; m[n++] = 0x7DU; m[n++] = 0x4DU; m[n++] = 0x44U; m[n++] = 0x10U;
    m[n++] = g_md16.seq.playing & 1U;
    m[n++] = (uint8_t)((bpm >> 7) & 0x7FU);
    m[n++] = (uint8_t)(bpm & 0x7FU);
    m[n++] = g_md16.cur_bank & 3U;
    m[n++] = g_md16.seq.cur_pat & 15U;
    m[n++] = g_md16.km.active_kit_id & 15U;
    m[n++] = g_md16.ui.sel_track & 15U;
    m[n++] = (uint8_t)(mut & 0x7FU);
    m[n++] = (uint8_t)((mut >> 7) & 0x7FU);
    m[n++] = (uint8_t)((mut >> 14) & 0x03U);
    m[n++] = g_md16.seq.song_mode_active & 1U;
    m[n++] = g_md16.ui.knob_page & 3U;
    m[n++] = g_md16.ui.knob_row & 1U;
    m[n++] = g_md16.ui.kit_dirty & 1U;
    for (uint8_t i = 0U; i < 8U; ++i) {
        uint8_t ch = (uint8_t)g_md16.km.kit_live.name[i];
        m[n++] = (ch >= 32U && ch < 127U) ? ch : 32U;
    }
    m[n++] = 0xF7U;
    md16_sx_send(port, m, n);
}

static void md16_sx_send_master(uint8_t port) {
    const MasterConfig *mc = &g_md16.km.kit_live.master;
    uint8_t m[24];
    size_t n = 0U;
    m[n++] = 0xF0U; m[n++] = 0x7DU; m[n++] = 0x4DU; m[n++] = 0x44U; m[n++] = 0x12U;
    m[n++] = mc->echo_time  & 0x7FU;
    m[n++] = mc->echo_fb    & 0x7FU;
    m[n++] = mc->echo_filt  & 0x7FU;
    m[n++] = mc->echo_lvl   & 0x7FU;
    m[n++] = mc->rbox_pred  & 0x7FU;
    m[n++] = mc->rbox_dec   & 0x7FU;
    m[n++] = mc->rbox_damp  & 0x7FU;
    m[n++] = mc->rbox_gate  & 0x7FU;
    m[n++] = mc->rbox_lev   & 0x7FU;
    m[n++] = mc->dyn_thresh & 0x7FU;
    m[n++] = mc->dyn_ratio  & 0x7FU;
    m[n++] = mc->dyn_lo     & 0x7FU;
    m[n++] = mc->dyn_hi     & 0x7FU;
    m[n++] = mc->dyn_makeup & 0x7FU;
    m[n++] = 0xF7U;
    md16_sx_send(port, m, n);
}

static void md16_sx_send_track(uint8_t port, uint8_t trk) {
    trk &= 15U;
    const TrackConfig *tc = &g_md16.km.kit_live.tracks[trk];
    const Pattern *pat    = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
    uint8_t m[48];
    size_t n = 0U;
    m[n++] = 0xF0U; m[n++] = 0x7DU; m[n++] = 0x4DU; m[n++] = 0x44U; m[n++] = 0x11U;
    m[n++] = trk;
    m[n++] = tc->machine_id & 0x7FU;
    for (uint8_t i = 0U; i < 8U; ++i) m[n++] = tc->params[i] & 0x7FU;
    m[n++] = tc->vol & 0x7FU;
    m[n++] = (uint8_t)((int32_t)tc->pan + 64) & 0x7FU;
    m[n++] = tc->fltw & 0x7FU;
    m[n++] = (tc->eq_freq_gain >> 4) & 0x0FU;
    m[n++] = tc->eq_freq_gain & 0x0FU;
    m[n++] = (tc->am_depth_freq >> 4) & 0x0FU;
    m[n++] = tc->am_depth_freq & 0x0FU;
    m[n++] = (tc->lfo_dest >> 4) & 0x0FU;
    m[n++] = tc->lfo_dest & 0x0FU;
    m[n++] = tc->lfo_speed & 0x7FU;
    m[n++] = (uint8_t)((int32_t)tc->lfo_depth + 64) & 0x7FU;
    m[n++] = (tc->lfo_shape_mode >> 4) & 0x07U;
    m[n++] = tc->lfo_shape_mode & 0x0FU;
    m[n++] = tc->send_split & 0x0FU;
    m[n++] = (tc->flags >> 1) & 0x07U;
    m[n++] = tc->aux[6] & 0x0FU; /* RTRG */
    m[n++] = (tc->aux[7] > 0U) ? (tc->aux[7] & 0x0FU) : 3U; /* RTIM */
    m[n++] = pat->trk_len[trk] & 0x7FU;
    /* 64-bit trig mask packed into 10 x 7-bit bytes */
    uint64_t trig = pat->trig[trk];
    for (uint8_t b = 0U; b < 10U; ++b) {
        m[n++] = (uint8_t)((trig >> (b * 7U)) & 0x7FU);
    }
    m[n++] = 0xF7U;
    md16_sx_send(port, m, n);
}

/* White key bit index (0..26) for each of the 16 sequencer steps */
static const uint8_t g_white_key_bit[16] = {
    0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26
};

/* F3..G5 (27-key silicone piano layout: 16 white keys + 11 black keys)
 * Bit index 0=F3(W0), 1=F#3(B0), 2=G3(W1), 3=G#3(B1), 4=A3(W2), 5=A#3(B2), 6=B3(W3),
 * 7=C4(W4), 8=C#4(B3), 9=D4(W5), 10=D#4(B4), 11=E4(W6), 12=F4(W7), 13=F#4(B5),
 * 14=G4(W8), 15=G#4(B6), 16=A4(W9), 17=A#4(B7), 18=B4(W10), 19=C5(W11), 20=C#5(B8),
 * 21=D5(W12), 22=D#5(B9), 23=E5(W13), 24=F5(W14), 25=F#5(B10), 26=G5(W15). */
static const int8_t g_key_white_idx[27] = {
     0, -1,  1, -1,  2, -1,  3,  4, -1,  5, -1,  6,  7, -1,
     8, -1,  9, -1, 10, 11, -1, 12, -1, 13, 14, -1, 15
};
static const int8_t g_key_black_idx[27] = {
    -1,  0, -1,  1, -1,  2, -1, -1,  3, -1,  4, -1, -1,  5,
    -1,  6, -1,  7, -1, -1,  8, -1,  9, -1, -1, 10, -1
};

static void md16_audition_track(uint8_t trk) {
    uint8_t t = trk & 15U;
    TriggerEvent ev;
    kit_eval_step_params(&g_md16.km, &g_md16.plocks,
                         &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U],
                         g_md16.seq.cur_pat & 15U, t, 0U,
                         &ev, NULL, NULL, NULL, NULL);
    ev.type = EVT_NOTE_ON;
    /* Honor choke groups (CH/OH) and Retrig rolls on monophonic track voice; others use 6-voice poly pool */
    uint8_t choke_grp = (g_md16.km.kit_live.tracks[t].flags >> 1) & 0x07U;
    ev.track = (choke_grp != 0U || ev.retrig_cnt > 0U) ? t : (uint8_t)(0x80U | t);
    (void)dsp_spsc_push_trig(&g_md16.trig_q, &ev);
}

static void md16_play_poly_key(uint8_t key_0_26) {
    uint8_t trk = g_md16.ui.sel_track & 15U;
    TriggerEvent ev;
    kit_eval_step_params(&g_md16.km, &g_md16.plocks,
                         &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U],
                         g_md16.seq.cur_pat & 15U, trk, 0U,
                         &ev, NULL, NULL, NULL, NULL);
    ev.type  = EVT_NOTE_ON;
    ev.track = (uint8_t)(0x80U | trk); /* 6-voice polyphonic chord pool */
    /* Exact 12-TET concert pitch: key 0 = F3 (MIDI 53) .. key 26 = G5 (MIDI 79) */
    int32_t pitch = 53 + (int32_t)key_0_26 + (int32_t)g_poly_oct * 12;
    if (pitch < 12) pitch = 12;
    if (pitch > 120) pitch = 120;
    ev.params[0] = (uint8_t)pitch;
    (void)dsp_spsc_push_trig(&g_md16.trig_q, &ev);
}

static const uint8_t g_mach_cycle[23] = {
    M_TRX_BD, M_TRX_SD, M_TRX_CH, M_TRX_OH, M_TRX_CP, M_TRX_TOM, M_TRX_CB, M_TRX_RS,
    M_EFM_BD, M_EFM_SD, M_EFM_HH, M_EFM_PERC, M_EFM_XT,
    M_PI_MODAL, M_PI_KS,
    M_GND_SIN, M_GND_NS, M_GND_IMP,
    M_NFX_UC, M_BCTR,
    M_E12_ROM, M_RAM_REC, M_RAM_PLAY
};

static void md16_step_machine(int32_t delta) {
    TrackConfig *tc = &g_md16.km.kit_live.tracks[g_md16.ui.sel_track & 15U];
    int32_t cur_i = 0;
    for (int32_t i = 0; i < 23; ++i) {
        if (g_mach_cycle[i] == tc->machine_id) { cur_i = i; break; }
    }
    int32_t next_i = (cur_i + delta) % 23;
    if (next_i < 0) next_i += 23;
    tc->machine_id = g_mach_cycle[next_i];
    g_md16.ui.kit_dirty = 1U;
    if (tc->machine_id == M_NFX_UC)        ui_toast(&g_md16.ui, "X.11: NFX-UC 4V CHORD", 900U);
    else if (tc->machine_id == M_EFM_XT)   ui_toast(&g_md16.ui, "X.11: EFM-XT MELODIC FM", 900U);
    else if (tc->machine_id == M_BCTR)     ui_toast(&g_md16.ui, "X.11: BCTR BIT-GLITCH", 900U);
    else if (tc->machine_id == M_RAM_REC)  ui_toast(&g_md16.ui, "UW: RAM-REC SAMPLER", 900U);
    else if (tc->machine_id == M_RAM_PLAY) ui_toast(&g_md16.ui, "UW: RAM-PLAY SLICER", 900U);
    md16_audition_track(g_md16.ui.sel_track);
    ui_mark_all_dirty(&g_md16.ui);
}

static void md16_load_kit_slot(uint8_t kid) {
    kid &= 15U;
    g_md16.km.active_kit_id = kid;
    g_md16.seq.patterns[g_md16.seq.cur_pat & 15U].kit_id = kid;
    g_md16.km.kit_saved = g_md16.bank_kits[kid];
    g_md16.km.kit_live  = g_md16.bank_kits[kid];
    (void)kit_reload_atomic(&g_md16.km, &g_md16.trig_q);
    g_md16.ui.kit_dirty = 0U;
    char msg[24];
    char kname[12];
    memcpy(kname, g_md16.km.kit_live.name, 11);
    kname[11] = '\0';
    snprintf(msg, sizeof(msg), "KIT: %s", kname);
    ui_toast(&g_md16.ui, msg, 1100U);
    ui_mark_all_dirty(&g_md16.ui);
}

static void md16_switch_bank(uint8_t new_bank) {
    new_bank &= 3U;
    g_md16.cur_bank       = new_bank;
    g_md16.ui.active_bank = new_bank;
    static const char *const k_loaded[4] = {
        "BANK A LOADED", "BANK B LOADED", "BANK C LOADED", "BANK D LOADED"
    };
    static const char *const k_empty[4] = {
        "BANK A (RAM)", "BANK B (EMPTY)", "BANK C (EMPTY)", "BANK D (EMPTY)"
    };
    if (bank_flash_load(new_bank, g_md16.bank_kits, g_md16.seq.patterns,
                        g_md16.seq.song_rows, &g_md16.seq.song_row_count, &g_md16.plocks)) {
        uint8_t kid = g_md16.seq.patterns[g_md16.seq.cur_pat & 15U].kit_id & 0x0FU;
        g_md16.km.kit_saved     = g_md16.bank_kits[kid];
        g_md16.km.kit_live      = g_md16.bank_kits[kid];
        g_md16.km.active_kit_id = kid;
        (void)kit_reload_atomic(&g_md16.km, &g_md16.trig_q);
        g_md16.ui.kit_dirty = 0U;
        ui_toast(&g_md16.ui, k_loaded[new_bank], 1200U);
    } else {
        ui_toast(&g_md16.ui, k_empty[new_bank], 1200U);
    }
    ui_mark_all_dirty(&g_md16.ui);
}

void md16_fm1_init(void) {
    g_md16_ready = 0U;
    MD16_MEM_BARRIER();
    md16_app_init(&g_md16);
    /* Start in intuitive PADS mode (white keys play 16 drums live; tap REC for Step Grid) */
    g_md16.ui.pad_mode = 1U;
    g_md16.ui.pat_mode = 0U;
    /* Read physical master volume knob immediately so audio_output.c unmutes */
    struct fm1_controls st;
    fm1_controls_read(&st);
    groove_master_update(st.knob);
    for (unsigned i = 0U; i < 41U; ++i) fm1_led_set(i, 0);
    g_prev_keys      = st.keys;
    g_prev_buttons   = st.buttons;
    g_prev_step_leds = 0U; /* Matches actual hardware state (all OFF) */
    g_prev_btn_leds  = 0U; /* Forces first poll to light all backlit menu buttons! */
    /* Enable Bluetooth Audio + BLE-MIDI Peripheral so iPhone/iPad can connect wirelessly */
    (void)fm1_bluetooth_configure(FM1_BT_AUDIO | FM1_BT_MIDI);
    MD16_MEM_BARRIER();
    g_md16_ready = 1U;
}

/* Called from fm1_open/app/board/audio.c inside fm1_audio_irq (RAM-resident) */
MD16_AT_RAM int md16_fm1_render_q23(int32_t *out_q23_256) {
    if (!g_md16_ready) {
        for (uint32_t i = 0; i < MD16_HW_BLOCK_FRAMES * 2U; ++i) out_q23_256[i] = 0;
        return 0;
    }
    int16_t pcm16[MD16_HW_BLOCK_FRAMES * 2U];
    md16_app_core1_audio_block(&g_md16, pcm16);
    for (uint32_t i = 0; i < MD16_HW_BLOCK_FRAMES * 2U; ++i) {
        out_q23_256[i] = ((int32_t)pcm16[i]) << 8; /* Signed Q15 -> Q23 */
    }
    return 0;
}

/* Live USB-C / Bluetooth Audio IN capture into RAM-RC uw_buf (22.05 kHz u-law) */
MD16_AT_RAM void md16_fm1_capture_ext_q23(const int32_t *ext_q23_256) {
    if (!g_md16_ready || !ext_q23_256) return;
    UwRecState *rec = &g_md16.dsp.shared.uw_rec;
    if (!rec->active || !rec->src_ext) return;
    const float inv_q23 = 1.0f / 8388608.0f;
    for (uint32_t n = 0U; n < MD16_HW_BLOCK_FRAMES; ++n) {
        float l = (float)ext_q23_256[n * 2U + 0U] * inv_q23;
        float r = (float)ext_q23_256[n * 2U + 1U] * inv_q23;
        float mono = 0.5f * (l + r);
        rec->lpf_z1 += 0.62f * (mono - rec->lpf_z1);
        rec->lpf_z2 += 0.62f * (rec->lpf_z1 - rec->lpf_z2);
        if ((n & 1U) == 0U) {
            uint32_t wp = rec->write_pos;
            if (wp < rec->len_samples && wp < MD16_UW_BUF_LEN) {
                g_md16.dsp.shared.uw_buf[wp] = ulaw_encode(tanh_fast(rec->lpf_z2));
                rec->write_pos = wp + 1U;
                rec->valid_len = wp + 1U;
            } else {
                rec->active = 0U;
                break;
            }
        }
    }
}

/* Called periodically from fm1_open control task loop on CPU0 */
void md16_fm1_control_poll(void) {
    struct fm1_controls st;
    fm1_controls_read(&st);

    /* 0. Complete asynchronous Bluetooth BLE-MIDI Peripheral init once stack is ready */
    if (g_bt_init_stage == 2U) {
        if (fm1_bluetooth_configure(FM1_BT_AUDIO | FM1_BT_MIDI) == 0) g_bt_init_stage = 1U;
    } else if (g_bt_init_stage == 1U) {
        int r = fm1_ble_set_role(FM1_BLE_PERIPHERAL);
        if (r == 0 || (r != -2 && r != -3)) g_bt_init_stage = 0U;
    }

    /* 0b. Drive real hardware master volume knob -> fm1_engine_output_level() */
    groove_master_update(st.knob);

    /* 1. 27-key silicone keyboard edge decode */
    uint32_t kdiff = st.keys ^ g_prev_keys;
    if (kdiff) {
        for (uint8_t k = 0; k < 27U; ++k) {
            if ((kdiff >> k) & 1U) {
                bool down = ((st.keys >> k) & 1U) != 0U;
                if (g_md16.ui.chromatic_on) {
                    /* POLY 6-VOICE CHORD MODE: all 27 keys (white + black) play chords! */
                    fm1_led_set((unsigned)k + 14U, down ? 1 : 0);
                    if (down) md16_play_poly_key(k);
                } else if (g_key_white_idx[k] >= 0) {
                    uint8_t w = (uint8_t)g_key_white_idx[k];
                    if (g_md16.input.shift_held) {
                        if (down) {
                            if (g_md16.ui.pat_mode && w < 4U) {
                                /* SHIFT + W1..W4 in PAT mode: switch Flash Bank A..D */
                                md16_switch_bank(w);
                            } else {
                                /* SHIFT + W1..W16: instant Track Select 1..16 in any mode */
                                g_md16.ui.sel_track = w;
                                ui_mark_all_dirty(&g_md16.ui);
                            }
                        }
                    } else if (g_md16.ui.view_mode == UI_VIEW_SONG) {
                        if (down) {
                            SongRow sr;
                            memset(&sr, 0, sizeof(sr));
                            sr.pat_id    = w;
                            sr.repeats   = 1U;
                            sr.length    = g_md16.seq.patterns[w].master_len;
                            sr.mute_mask = g_md16.seq.mute_mask;
                            if (sequencer_song_add_row(&g_md16.seq, &sr)) {
                                g_md16.ui.song_cursor = (uint8_t)(g_md16.seq.song_row_count - 1U);
                                ui_toast(&g_md16.ui, "SONG ROW ADDED", 800U);
                            }
                            ui_mark_all_dirty(&g_md16.ui);
                        }
                    } else if (g_md16.ui.pat_mode) {
                        if (down) {
                            if (!g_md16.seq.playing && g_md16.seq.chain_len == 0U) {
                                sequencer_select_pattern_now(&g_md16.seq, w);
                            } else {
                                sequencer_chain_push(&g_md16.seq, w, 1U);
                            }
                            ui_mark_all_dirty(&g_md16.ui);
                        }
                    } else if (g_md16.ui.pad_mode && !g_md16.ui.mute_mode &&
                               g_md16.ui.edit_submode == UI_EDIT_TRIG) {
                        /* Intuitive PAD MODE: tap white key 1..16 to play drum (+ Live Rec Overdub!) */
                        if (down) {
                            g_md16.ui.sel_track = w;
                            md16_audition_track(w);
                            if (g_md16.ui.live_rec_on && g_md16.seq.playing) {
                                uint8_t cur_s = g_md16.seq.trk_step[w] & 63U;
                                g_md16.seq.patterns[g_md16.seq.cur_pat & 15U].trig[w] |= (1ULL << cur_s);
                            }
                            ui_mark_all_dirty(&g_md16.ui);
                        }
                    } else {
                        /* STEP SEQ / MUTE / ACCENT / SLIDE / SWING mode */
                        input_on_white_key(&g_md16.input, &g_md16.ui, &g_md16.seq, w, down);
                    }
                } else if (g_key_black_idx[k] >= 0) {
                    input_on_black_key(&g_md16.input, &g_md16.ui, &g_md16.seq,
                                       (uint8_t)g_key_black_idx[k], down);
                }
            }
        }
        g_prev_keys = st.keys;
    }

    /* 2. Physical FM-1 panel buttons (MD-16 v2 dual-use SHIFT/FUNCTION map) */
    uint32_t bdiff = st.buttons ^ g_prev_buttons;
    if (bdiff) {
        for (uint8_t b = 0; b < 14U; ++b) {
            if (!((bdiff >> b) & 1U)) continue;
            bool down = ((st.buttons >> b) & 1U) != 0U;
            bool sh   = (g_md16.input.shift_held != 0U);
            switch (b) {
                case FM1_BTN_GLO:
                    /* Dedicated SHIFT (FUNCTION) hold-modifier: zero destructive tap action */
                    g_md16.input.shift_held = down ? 1U : 0U;
                    g_md16.ui.shift_held    = g_md16.input.shift_held;
                    g_md16.ui.dirty_strips |= 0x6041U; /* Header + Bridge + Footer */
                    break;

                case FM1_BTN_PLAY:
                    if (sh) {
                        /* Hold GLO + PLAY: X.11 FILL Condition Trigger! */
                        g_md16.seq.fill_held = down ? 1U : 0U;
                        if (down) ui_toast(&g_md16.ui, "FILL ACTIVE", 600U);
                    } else if (down) {
                        if (g_md16.seq.playing) sequencer_stop(&g_md16.seq);
                        else                    sequencer_start(&g_md16.seq);
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_REC:
                    if (down) {
                        if (g_md16.ui.view_mode == UI_VIEW_GLOBAL) {
                            /* TAP TEMPO inside Quick Menu / Master Cmds */
                            uint32_t now = fm1_hal_millis();
                            uint32_t dt  = now - g_last_tap_ms;
                            g_last_tap_ms = now;
                            if (dt >= 200U && dt <= 2000U) {
                                uint32_t bpm10 = 600000U / dt;
                                if (bpm10 < 300U) bpm10 = 300U;
                                if (bpm10 > 3000U) bpm10 = 3000U;
                                g_md16.seq.global_bpm_x10 = (uint16_t)bpm10;
                                char tb[24];
                                snprintf(tb, sizeof(tb), "TAP: %u.%u BPM", (unsigned)(bpm10 / 10U), (unsigned)(bpm10 % 10U));
                                ui_toast(&g_md16.ui, tb, 900U);
                            } else {
                                ui_toast(&g_md16.ui, "TAP AGAIN...", 700U);
                            }
                        } else if (sh) {
                            /* SHIFT + REC: Toggle Live Record Overdub */
                            g_md16.ui.live_rec_on ^= 1U;
                            if (g_md16.ui.live_rec_on) {
                                g_md16.ui.pad_mode     = 1U;
                                g_md16.ui.chromatic_on = 0U;
                                ui_toast(&g_md16.ui, "LIVE REC OVERDUB ON", 1000U);
                            } else {
                                ui_toast(&g_md16.ui, "LIVE REC OFF", 800U);
                            }
                        } else {
                            /* Primary: cycle PADS -> STEP -> POLY -> PADS */
                            g_md16.ui.pat_mode     = 0U;
                            g_md16.ui.mute_mode    = 0U;
                            g_md16.ui.edit_submode = UI_EDIT_TRIG;
                            g_md16.ui.view_mode    = UI_VIEW_MAIN;
                            if (g_md16.ui.pad_mode) {
                                g_md16.ui.pad_mode     = 0U;
                                g_md16.ui.chromatic_on = 0U; /* -> STEP */
                            } else if (!g_md16.ui.chromatic_on) {
                                g_md16.ui.chromatic_on = 1U; /* -> POLY */
                                for (unsigned i = 14U; i < 41U; ++i) fm1_led_set(i, 0);
                                g_prev_step_leds = 0U;
                            } else {
                                g_md16.ui.chromatic_on = 0U;
                                g_md16.ui.pad_mode     = 1U; /* -> PADS */
                                g_prev_step_leds = 0xFFFFU;
                            }
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_ARP:
                    if (down) {
                        if (g_md16.ui.view_mode == UI_VIEW_GLOBAL) {
                            /* UNMUTE ALL inside Quick Menu / Master Cmds */
                            g_md16.seq.mute_mask = 0U;
                            ui_toast(&g_md16.ui, "ALL UNMUTED!", 900U);
                        } else if (sh) {
                            /* SHIFT + ARP: Direct 6-Voice Poly toggle */
                            g_md16.ui.chromatic_on ^= 1U;
                            g_md16.ui.pad_mode      = g_md16.ui.chromatic_on ? 0U : 1U;
                            g_md16.ui.view_mode     = UI_VIEW_MAIN;
                            for (unsigned i = 14U; i < 41U; ++i) fm1_led_set(i, 0);
                            g_prev_step_leds = 0xFFFFU;
                        } else {
                            /* Primary: CTRL-ALL Latch */
                            g_md16.ui.ctrl_all_on ^= 1U;
                            g_md16.input.b10_held  = g_md16.ui.ctrl_all_on;
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_HOME:
                    if (down) {
                        if (g_md16.input.b9_held) {
                            /* Hold BLK9 (CLEAR) + HOME: Clear entire active Pattern! */
                            sequencer_pattern_init(&g_md16.seq.patterns[g_md16.seq.cur_pat & 15U],
                                                   g_md16.seq.patterns[g_md16.seq.cur_pat & 15U].master_len);
                            ui_toast(&g_md16.ui, "PATTERN CLEARED", 1000U);
                        } else if (sh) {
                            /* SHIFT + HOME: Immediate Atomic RELOAD KIT (Quick Reset!) */
                            (void)kit_reload_atomic(&g_md16.km, &g_md16.trig_q);
                            g_md16.ui.ctrl_all_on = 0U;
                            g_md16.input.b10_held = 0U;
                            g_md16.ui.kit_dirty   = 0U;
                            ui_toast(&g_md16.ui, "KIT RELOADED", 1000U);
                        } else {
                            /* Double-tap HOME (<400ms): Master PANIC (Kill All Notes/Tails!) */
                            uint32_t now = fm1_hal_millis();
                            if ((now - g_last_home_ms) < 400U) {
                                md16_trigger_panic();
                                g_last_home_ms = 0U;
                            } else {
                                g_last_home_ms = now;
                            }
                            /* Primary: Safe Escape to Main View (preserves tweaks!) */
                            g_md16.ui.pat_mode     = 0U;
                            g_md16.ui.mute_mode    = 0U;
                            g_md16.ui.edit_submode = UI_EDIT_TRIG;
                            g_md16.ui.held_step          = 0xFFU;
                            g_md16.input.held_white_mask = 0U;
                            g_md16.ui.view_mode          = UI_VIEW_MAIN;
                            sequencer_song_enable(&g_md16.seq, false);
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_SEQ:
                    if (down) {
                        if (sh) {
                            /* SHIFT + SEQ: Toggle Song Mode */
                            bool en = (g_md16.ui.view_mode != UI_VIEW_SONG);
                            g_md16.ui.view_mode = en ? UI_VIEW_SONG : UI_VIEW_MAIN;
                            g_md16.ui.pat_mode  = 0U;
                            sequencer_song_enable(&g_md16.seq, en && g_md16.seq.song_row_count > 0U);
                        } else {
                            /* Primary: Pattern Select / Chain Mode */
                            g_md16.ui.pat_mode ^= 1U;
                            if (g_md16.ui.pat_mode) {
                                g_md16.seq.chain_len = 0U;
                                g_md16.ui.view_mode  = UI_VIEW_MAIN;
                            }
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_EDIT:
                    if (down) {
                        if (sh) {
                            /* SHIFT + EDIT: Toggle Quick Menu / Master Commands View */
                            g_md16.ui.view_mode = (g_md16.ui.view_mode == UI_VIEW_GLOBAL)
                                                  ? UI_VIEW_MAIN : UI_VIEW_GLOBAL;
                            ui_mark_all_dirty(&g_md16.ui);
                        } else if (g_md16.ui.view_mode == UI_VIEW_GLOBAL) {
                            /* Inside Quick Menu: Cycle Page 1 -> Page 2 -> Page 3 */
                            g_md16.ui.global_page = (uint8_t)((g_md16.ui.global_page + 1U) % 3U);
                            ui_mark_all_dirty(&g_md16.ui);
                        } else {
                            /* Primary: Cycle all 23 Audio / X.11 / UW Sound Engines + audition */
                            md16_step_machine(1);
                        }
                    }
                    break;

                case FM1_BTN_SCL:
                    if (down) {
                        if (sh) {
                            /* SHIFT + SCL: Cycle Pattern Length 16 -> 32 -> 48 -> 64 */
                            Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
                            uint8_t nl = (pat->master_len < 32U) ? 32U :
                                         (pat->master_len < 48U) ? 48U :
                                         (pat->master_len < 64U) ? 64U : 16U;
                            pat->master_len = nl;
                            for (uint8_t t = 0U; t < 16U; ++t) pat->trk_len[t] = nl;
                            static const char *const k_len[4] = {
                                "LENGTH: 16 STEPS", "LENGTH: 32 STEPS",
                                "LENGTH: 48 STEPS", "LENGTH: 64 STEPS"
                            };
                            ui_toast(&g_md16.ui, k_len[(nl / 16U) - 1U], 900U);
                        } else {
                            /* Primary: SYNTHESIS page; re-tap flips TOP A-D <-> BOT E-H */
                            if (g_md16.ui.knob_page == 0U && g_md16.ui.view_mode == UI_VIEW_MAIN) {
                                g_md16.ui.knob_row ^= 1U;
                            } else {
                                g_md16.ui.knob_page = 0U;
                                g_md16.ui.view_mode = UI_VIEW_MAIN;
                            }
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_ENV:
                    if (down) {
                        if (sh) {
                            /* SHIFT + ENV: Switch Complete Kit live (K01..K16)! */
                            md16_load_kit_slot((uint8_t)((g_md16.km.active_kit_id + 1U) & 15U));
                        } else {
                            /* Primary: TRACK FX page; re-tap flips TOP A-D <-> BOT E-H */
                            if (g_md16.ui.knob_page == 1U && g_md16.ui.view_mode == UI_VIEW_MAIN) {
                                g_md16.ui.knob_row ^= 1U;
                            } else {
                                g_md16.ui.knob_page = 1U;
                                g_md16.ui.view_mode = UI_VIEW_MAIN;
                            }
                            ui_mark_all_dirty(&g_md16.ui);
                        }
                    }
                    break;

                case FM1_BTN_LFO:
                    if (down) {
                        if (sh) {
                            /* SHIFT + LFO: Cycle Active Track LFO Mode (FREE -> TRIG -> HOLD) */
                            TrackConfig *tc = &g_md16.km.kit_live.tracks[g_md16.ui.sel_track & 15U];
                            uint8_t mode = (uint8_t)(((tc->lfo_shape_mode & 0x03U) + 1U) % 3U);
                            tc->lfo_shape_mode = (uint8_t)((tc->lfo_shape_mode & 0xFCU) | mode);
                            ParamCmd cmd = { CMD_SET_LFO, g_md16.ui.sel_track, 3U, tc->lfo_shape_mode, 0U, 0U };
                            dsp_spsc_push_cmd(&g_md16.param_q, &cmd);
                            static const char *const k_lm[3] = { "LFO: FREE", "LFO: TRIG", "LFO: HOLD" };
                            ui_toast(&g_md16.ui, k_lm[mode], 900U);
                        } else {
                            /* Primary: ROUTING page; re-tap flips TOP A-D <-> BOT E-H */
                            if (g_md16.ui.knob_page == 2U && g_md16.ui.view_mode == UI_VIEW_MAIN) {
                                g_md16.ui.knob_row ^= 1U;
                            } else {
                                g_md16.ui.knob_page = 2U;
                                g_md16.ui.view_mode = UI_VIEW_MAIN;
                            }
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_FX:
                    if (down) {
                        if (sh) {
                            /* SHIFT + FX: Cycle Accent / Slide / Swing Step Grid Editor */
                            g_md16.ui.edit_submode = (uint8_t)((g_md16.ui.edit_submode + 1U) & 3U);
                            g_md16.ui.pad_mode     = 0U;
                            g_md16.ui.view_mode    = UI_VIEW_MAIN;
                            static const char *const k_ed[4] = {
                                "GRID: TRIGS", "GRID: ACCENT", "GRID: SLIDE", "GRID: SWING"
                            };
                            ui_toast(&g_md16.ui, k_ed[g_md16.ui.edit_submode], 900U);
                        } else {
                            /* Primary: MASTER 12-Dial page; re-tap cycles A-D -> E-H -> I-L */
                            if (g_md16.ui.knob_page == 3U && g_md16.ui.view_mode == UI_VIEW_MAIN) {
                                g_md16.ui.knob_row = (uint8_t)((g_md16.ui.knob_row + 1U) % 3U);
                            } else {
                                g_md16.ui.knob_page = 3U;
                                g_md16.ui.knob_row  = 0U;
                                g_md16.ui.view_mode = UI_VIEW_MAIN;
                            }
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_OCT_DOWN:
                    if (down) {
                        if (g_md16.ui.held_step != 0xFFU) {
                            /* Hold Step + OCT-: Nudge Micro-Timing earlier */
                            int8_t mt = 0;
                            TriggerEvent tmp;
                            memset(&tmp, 0, sizeof(tmp));
                            plock_apply_step(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                                             g_md16.ui.held_step, &tmp, NULL, NULL, &mt, NULL);
                            if (mt > -24) mt = (int8_t)(mt - 4);
                            plock_set(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                                      g_md16.ui.held_step, PL_MICRO_TIME, (uint8_t)(64 + mt));
                            g_md16.seq.patterns[g_md16.seq.cur_pat].trig[g_md16.ui.sel_track] |= (1ULL << g_md16.ui.held_step);
                            g_md16.input.plock_written = 1U;
                            g_md16.ui.dirty_strips |= 0x0040U;
                        } else if ((st.buttons >> FM1_BTN_REC) & 1U) {
                            /* Hold REC + OCT-: Rotate active track steps LEFT (-1) */
                            sequencer_rotate_track(&g_md16.seq, g_md16.seq.cur_pat, g_md16.ui.sel_track, -1);
                            ui_toast(&g_md16.ui, "ROTATE TRACK <-", 700U);
                        } else if (g_md16.ui.view_mode == UI_VIEW_GLOBAL) {
                            /* Inside Quick Menu: OCT- flips page backward (3/3 -> 2/3 -> 1/3) */
                            g_md16.ui.global_page = (uint8_t)((g_md16.ui.global_page + 2U) % 3U);
                        } else if (sh) {
                            if (g_md16.ui.view_mode == UI_VIEW_SONG) {
                                if (g_md16.ui.song_cursor > 0U) g_md16.ui.song_cursor--;
                            } else {
                                md16_switch_bank((uint8_t)((g_md16.cur_bank + 3U) & 3U));
                            }
                        } else if (g_md16.ui.chromatic_on) {
                            if (g_poly_oct > -2) g_poly_oct--;
                            g_md16.ui.poly_oct = g_poly_oct;
                        } else if (g_md16.ui.pad_mode) {
                            g_md16.ui.sel_track = (uint8_t)((g_md16.ui.sel_track + 15U) & 15U);
                            md16_audition_track(g_md16.ui.sel_track);
                        } else {
                            g_md16.ui.step_page = (uint8_t)((g_md16.ui.step_page + 3U) & 3U);
                        }
                        if (g_md16.ui.held_step == 0xFFU) ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_OCT_UP:
                    if (down) {
                        if (g_md16.ui.held_step != 0xFFU) {
                            /* Hold Step + OCT+: Nudge Micro-Timing later */
                            int8_t mt = 0;
                            TriggerEvent tmp;
                            memset(&tmp, 0, sizeof(tmp));
                            plock_apply_step(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                                             g_md16.ui.held_step, &tmp, NULL, NULL, &mt, NULL);
                            if (mt < 24) mt = (int8_t)(mt + 4);
                            plock_set(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                                      g_md16.ui.held_step, PL_MICRO_TIME, (uint8_t)(64 + mt));
                            g_md16.seq.patterns[g_md16.seq.cur_pat].trig[g_md16.ui.sel_track] |= (1ULL << g_md16.ui.held_step);
                            g_md16.input.plock_written = 1U;
                            g_md16.ui.dirty_strips |= 0x0040U;
                        } else if ((st.buttons >> FM1_BTN_REC) & 1U) {
                            /* Hold REC + OCT+: Rotate active track steps RIGHT (+1) */
                            sequencer_rotate_track(&g_md16.seq, g_md16.seq.cur_pat, g_md16.ui.sel_track, +1);
                            ui_toast(&g_md16.ui, "ROTATE TRACK ->", 700U);
                        } else if (g_md16.ui.view_mode == UI_VIEW_GLOBAL) {
                            /* Inside Quick Menu: OCT+ flips page forward (1/3 -> 2/3 -> 3/3) */
                            g_md16.ui.global_page = (uint8_t)((g_md16.ui.global_page + 1U) % 3U);
                        } else if (sh) {
                            if (g_md16.ui.view_mode == UI_VIEW_SONG) {
                                if (g_md16.ui.song_cursor + 1U < MD16_MAX_SONG_ROWS) g_md16.ui.song_cursor++;
                            } else {
                                md16_switch_bank((uint8_t)((g_md16.cur_bank + 1U) & 3U));
                            }
                        } else if (g_md16.ui.chromatic_on) {
                            if (g_poly_oct < 2) g_poly_oct++;
                            g_md16.ui.poly_oct = g_poly_oct;
                        } else if (g_md16.ui.pad_mode) {
                            g_md16.ui.sel_track = (uint8_t)((g_md16.ui.sel_track + 1U) & 15U);
                            md16_audition_track(g_md16.ui.sel_track);
                        } else {
                            g_md16.ui.step_page = (uint8_t)((g_md16.ui.step_page + 1U) & 3U);
                        }
                        if (g_md16.ui.held_step == 0xFFU) ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                case FM1_BTN_SAVE:
                    if (down) {
                        /* Always snapshot live kit into kit_saved + active bank kit */
                        uint8_t kid = g_md16.km.active_kit_id & 15U;
                        g_md16.km.kit_saved     = g_md16.km.kit_live;
                        g_md16.bank_kits[kid]   = g_md16.km.kit_live;
                        g_md16.ui.kit_dirty     = 0U;
                        if (sh) {
                            /* SHIFT + SAVE: Commit active Bank (A-D) to User Flash */
                            bool ok = bank_flash_save(g_md16.cur_bank, g_md16.bank_kits,
                                                      g_md16.seq.patterns, g_md16.seq.song_rows,
                                                      g_md16.seq.song_row_count, &g_md16.plocks,
                                                      &g_md16.param_q, &g_md16.dsp.shared.xip_muted_ack);
                            ui_toast(&g_md16.ui, ok ? "FLASH BANK SAVED!" : "FLASH SAVE ERR", 1200U);
                        } else {
                            /* Primary: Fast RAM Kit Snapshot */
                            ui_toast(&g_md16.ui, "KIT SNAPSHOT SAVED", 900U);
                        }
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                    break;

                default:
                    break;
            }
        }
        g_prev_buttons = st.buttons;
    }

    /* 3. Physical FM-1 encoders: [0]=Left Wheel, [2..5]=K1..K4, [6]=Right Wheel */
    if (st.encoders[0] != 0) {
        if (g_md16.ui.held_step != 0xFFU) {
            /* Hold Step + Left Wheel: X.11 Ratchet Retriggers (0..15 rolls!) */
            TriggerEvent tmp;
            memset(&tmp, 0, sizeof(tmp));
            plock_apply_step(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                             g_md16.ui.held_step, &tmp, NULL, NULL, NULL, NULL);
            int32_t rc = (int32_t)tmp.retrig_cnt + (st.encoders[0] > 0 ? 1 : -1);
            if (rc < 0) rc = 0;
            if (rc > 15) rc = 15;
            plock_set(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                      g_md16.ui.held_step, PL_RTRG, (uint8_t)((rc << 4) | 3U));
            g_md16.seq.patterns[g_md16.seq.cur_pat].trig[g_md16.ui.sel_track] |= (1ULL << g_md16.ui.held_step);
            g_md16.input.plock_written = 1U;
            g_md16.ui.dirty_strips |= 0x0040U;
        } else if (g_md16.input.shift_held) {
            /* SHIFT + Left Wheel: Flip Half-Knob Row TOP A-D <-> BOT E-H */
            g_md16.ui.knob_row ^= 1U;
            g_md16.ui.dirty_strips |= 0x07FCU;
        } else if (g_md16.ui.view_mode == UI_VIEW_SONG) {
            int32_t row = (int32_t)g_md16.ui.song_cursor + (int32_t)st.encoders[0];
            if (row < 0) row = 0;
            if (row >= (int32_t)MD16_MAX_SONG_ROWS) row = (int32_t)MD16_MAX_SONG_ROWS - 1;
            g_md16.ui.song_cursor = (uint8_t)row;
            ui_mark_all_dirty(&g_md16.ui);
        } else if (g_md16.ui.view_mode == UI_VIEW_GLOBAL) {
            /* Inside Quick Menu: SELECT wheel flips pages 1/3 <-> 2/3 <-> 3/3 */
            g_md16.ui.global_page = (uint8_t)((g_md16.ui.global_page + (st.encoders[0] > 0 ? 1U : 2U)) % 3U);
            ui_mark_all_dirty(&g_md16.ui);
        } else {
            int32_t trk = (int32_t)g_md16.ui.sel_track + (int32_t)st.encoders[0];
            while (trk < 0) trk += 16;
            g_md16.ui.sel_track = (uint8_t)(trk % 16);
            if (!g_md16.seq.playing) md16_audition_track(g_md16.ui.sel_track);
            ui_mark_all_dirty(&g_md16.ui);
        }
    }
    if (st.encoders[1] != 0) {
        if ((st.buttons >> FM1_BTN_HOME) & 1U) {
            /* Hold HOME + ALGORITHM knob: Scroll all 16 Kits (K01..K16) forward/backward live! */
            int32_t nk = (int32_t)g_md16.km.active_kit_id + (st.encoders[1] > 0 ? 1 : -1);
            md16_load_kit_slot((uint8_t)(nk & 15));
        } else if (g_md16.input.shift_held) {
            /* GLO + ALGORITHM knob: Flip Half-Knob Row TOP A-D <-> BOT E-H */
            g_md16.ui.knob_row ^= 1U;
            g_md16.ui.dirty_strips |= 0x07FCU;
        } else {
            /* ALGORITHM knob: Browse all 23 Sound Engines forward/backward + audition! */
            md16_step_machine(st.encoders[1] > 0 ? 1 : -1);
        }
    }
    for (uint8_t e = 0; e < 4U; ++e) {
        int16_t raw = st.encoders[2U + e];
        if (raw != 0) {
            if (g_md16.ui.view_mode == UI_VIEW_GLOBAL) {
                int32_t dir = (raw > 0) ? 1 : -1;
                uint8_t gp = (uint8_t)(g_md16.ui.global_page % 3U);
                if (gp == 0U) {
                    if (e == 0U) {
                        /* Page 1 KNOB 1: Switch Kits K01..K16 live! */
                        md16_load_kit_slot((uint8_t)(((int32_t)g_md16.km.active_kit_id + dir) & 15));
                    } else if (e == 1U) {
                        /* Page 1 KNOB 2: Switch Patterns A01..A16! */
                        sequencer_select_pattern_now(&g_md16.seq, (uint8_t)(((int32_t)g_md16.seq.cur_pat + dir) & 15));
                        ui_mark_all_dirty(&g_md16.ui);
                    } else if (e == 2U) {
                        /* Page 1 KNOB 3: Pattern Length 16 / 32 / 48 / 64! */
                        Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
                        int32_t nl = (int32_t)pat->master_len + dir * 16;
                        if (nl < 16) nl = 16;
                        if (nl > 64) nl = 64;
                        pat->master_len = (uint8_t)nl;
                        for (uint8_t t = 0U; t < 16U; ++t) pat->trk_len[t] = (uint8_t)nl;
                        ui_mark_all_dirty(&g_md16.ui);
                    } else {
                        /* Page 1 KNOB 4: Switch Flash Bank A..D! */
                        md16_switch_bank((uint8_t)(((int32_t)g_md16.cur_bank + dir) & 3));
                    }
                } else if (gp == 1U) {
                    Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
                    MasterConfig *mc = &g_md16.km.kit_live.master;
                    if (e == 0U) {
                        /* Page 2 KNOB 1: Global Swing Amount (50..80%) */
                        int32_t sw = (int32_t)pat->swing_amt + dir;
                        if (sw < 50) sw = 50;
                        if (sw > 80) sw = 80;
                        pat->swing_amt = (uint8_t)sw;
                        ui_mark_all_dirty(&g_md16.ui);
                    } else if (e == 1U) {
                        /* Page 2 KNOB 2: Global Accent Level (0..127) */
                        int32_t ac = (int32_t)pat->accent_lvl + dir * 4;
                        if (ac < 0) ac = 0;
                        if (ac > 127) ac = 127;
                        pat->accent_lvl = (uint8_t)ac;
                        ui_mark_all_dirty(&g_md16.ui);
                    } else if (e == 2U) {
                        /* Page 2 KNOB 3: Master Compressor Makeup / Drive (0..127) */
                        int32_t mk = (int32_t)mc->dyn_makeup + dir * 4;
                        if (mk < 0) mk = 0;
                        if (mk > 127) mk = 127;
                        mc->dyn_makeup = (uint8_t)mk;
                        ParamCmd pc = { CMD_SET_MASTER, 0xFFU, 12U, mc->dyn_makeup, 0U, 0U };
                        (void)dsp_spsc_push_cmd(&g_md16.param_q, &pc);
                        g_md16.ui.kit_dirty = 1U;
                        ui_mark_all_dirty(&g_md16.ui);
                    } else {
                        /* Page 2 KNOB 4: Instant Randomizer (CW = Track, CCW = Full Pattern) */
                        if (dir > 0) md16_randomize_track(g_md16.ui.sel_track);
                        else         md16_randomize_pattern();
                    }
                } else {
                    if (e == 0U) {
                        /* Page 3 KNOB 1: Euclidean Rhythm Generator (0..16 hits!) */
                        int32_t nh = (int32_t)g_md16.ui.euclid_hits + dir;
                        if (nh < 0) nh = 0;
                        if (nh > 16) nh = 16;
                        md16_euclidean_track(g_md16.ui.sel_track, (uint8_t)nh);
                    } else if (e == 1U) {
                        /* Page 3 KNOB 2: MIDI Clock & Transport Out (24 PPQN) toggle */
                        g_md16.ui.midi_clk_out = (dir > 0) ? 1U : 0U;
                        ui_toast(&g_md16.ui, g_md16.ui.midi_clk_out ? "MIDI CLK OUT: ON" : "MIDI CLK OUT: OFF", 900U);
                        ui_mark_all_dirty(&g_md16.ui);
                    } else if (e == 2U) {
                        /* Page 3 KNOB 3: Momentary Live DJ Tempo Nudge (-3% / +3% for 350ms) */
                        if (g_nudge_until == 0U) g_nudge_base = g_md16.seq.global_bpm_x10;
                        int32_t delta_bpm = (int32_t)g_nudge_base * 3 / 100;
                        if (delta_bpm < 5) delta_bpm = 5;
                        int32_t nb = (int32_t)g_nudge_base + (dir > 0 ? delta_bpm : -delta_bpm);
                        if (nb < 300) nb = 300;
                        if (nb > 3000) nb = 3000;
                        g_md16.seq.global_bpm_x10 = (uint16_t)nb;
                        g_nudge_until = fm1_hal_millis() + 350U;
                        ui_toast(&g_md16.ui, dir > 0 ? "NUDGE +3%" : "NUDGE -3%", 350U);
                        ui_mark_all_dirty(&g_md16.ui);
                    } else {
                        /* Page 3 KNOB 4: Quick Kit Name Presets (custom ASCII via Coach SysEx 0x29!) */
                        static const char *const k_names[8] = {
                            "TECHNO  ", "ACID    ", "JUNGLE  ", "DUB-X11 ",
                            "AMBIENT ", "ELECTRO ", "INDSTR  ", "CUSTOM  "
                        };
                        g_kname_idx = (uint8_t)(((int32_t)g_kname_idx + dir) & 7);
                        memcpy(g_md16.km.kit_live.name, k_names[g_kname_idx], 8);
                        g_md16.bank_kits[g_md16.km.active_kit_id & 15U] = g_md16.km.kit_live;
                        g_md16.ui.kit_dirty = 1U;
                        ui_mark_all_dirty(&g_md16.ui);
                    }
                }
                continue;
            }
            /* Adaptive acceleration: slow turn = surgical +-2, fast spin = x5 sweep */
            int32_t mag = (raw < 0) ? -raw : raw;
            int32_t d   = (mag == 1) ? ((int32_t)raw * 2) : ((int32_t)raw * 5);
            if (d > 127) d = 127;
            if (d < -127) d = -127;
            input_on_knob(&g_md16.input, &g_md16.ui, &g_md16.seq, e, (int8_t)d);
        }
    }
    if (st.encoders[6] != 0) {
        if (g_md16.ui.held_step != 0xFFU) {
            /* Hold Step + Right Wheel: X.11 Conditional Trig (0..11) */
            uint8_t cond = 0U;
            TriggerEvent tmp;
            memset(&tmp, 0, sizeof(tmp));
            plock_apply_step(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                             g_md16.ui.held_step, &tmp, NULL, NULL, NULL, &cond);
            int32_t nc = (int32_t)cond + (st.encoders[6] > 0 ? 1 : -1);
            if (nc < 0) nc = 0;
            if (nc > 11) nc = 11;
            plock_set(&g_md16.plocks, g_md16.seq.cur_pat, g_md16.ui.sel_track,
                      g_md16.ui.held_step, PL_COND, (uint8_t)nc);
            g_md16.seq.patterns[g_md16.seq.cur_pat].trig[g_md16.ui.sel_track] |= (1ULL << g_md16.ui.held_step);
            g_md16.input.plock_written = 1U;
            g_md16.ui.dirty_strips |= 0x0040U;
        } else if (g_md16.input.shift_held && g_md16.ui.edit_submode == UI_EDIT_SWING) {
            Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
            int32_t sw = (int32_t)pat->swing_amt + (int32_t)st.encoders[6];
            if (sw < 50) sw = 50;
            if (sw > 80) sw = 80;
            pat->swing_amt = (uint8_t)sw;
            g_md16.ui.dirty_strips |= (g_md16.ui.view_mode == UI_VIEW_MAIN) ? 0x0800U : 0x7FFFU;
        } else {
            int32_t step = g_md16.input.shift_held ? 1 : 10; /* Fine 0.1 BPM or 1.0 BPM */
            int32_t nbpm = (int32_t)g_md16.seq.global_bpm_x10 + (int32_t)st.encoders[6] * step;
            if (nbpm < 300) nbpm = 300;
            if (nbpm > 3000) nbpm = 3000;
            g_md16.seq.global_bpm_x10 = (uint16_t)nbpm;
            g_md16.ui.dirty_strips |= (g_md16.ui.view_mode == UI_VIEW_MAIN) ? 0x0001U : 0x7FFFU;
        }
    }

    /* 4. Drain two-way Companion App SysEx commands (USB-MIDI & BLE-MIDI) */
    while (g_sx_rd != g_sx_wr) {
        Md16SysexCmd c = g_sx_q[g_sx_rd];
        g_sx_rd = (uint8_t)((g_sx_rd + 1U) % MD16_SX_Q_CAP);
        uint8_t port = c.port;
        g_sx_last_port = port;
        g_sx_connected = 1U;
        if (c.len == 0U) continue;
        uint8_t op = c.data[0];
        if (op == 0x01U) {
            /* REQ_STATE: optional arg[1] = specific track (0..15) or 0x7F = active track */
            md16_sx_send_global(port);
            md16_sx_send_master(port);
            uint8_t req_t = (c.len >= 2U && c.data[1] < 16U) ? c.data[1] : g_md16.ui.sel_track;
            md16_sx_send_track(port, req_t);
            md16_sx_send_panel(port, st.buttons);
        } else if (op == 0x20U && c.len >= 5U) {
            /* SET_PARAM(trk, page, dial, val) */
            uint8_t trk  = c.data[1] & 15U;
            uint8_t page = c.data[2] & 3U;
            uint8_t dial = c.data[3] & 7U;
            uint8_t val  = c.data[4] & 0x7FU;
            TrackConfig *tc = &g_md16.km.kit_live.tracks[trk];
            MasterConfig *mc = &g_md16.km.kit_live.master;
            ParamCmd pc; memset(&pc, 0, sizeof(pc));
            pc.track = trk; pc.value = val;
            if (page == 0U) {
                if (dial < 4U)      { tc->params[dial] = val; pc.cmd = CMD_SET_PARAM; pc.index = dial; }
                else if (dial == 4U){ tc->aux[6] = (uint8_t)(val >> 3) & 0x0FU; }
                else if (dial == 5U){ uint8_t rt = (uint8_t)((val >> 3) & 0x0FU); tc->aux[7] = rt ? rt : 1U; }
                else                { tc->params[dial] = val; pc.cmd = CMD_SET_PARAM; pc.index = dial; }
            } else if (page == 1U) {
                if (dial < 4U)      { tc->params[4U + dial] = val; pc.cmd = CMD_SET_PARAM; pc.index = (uint8_t)(4U + dial); }
                else if (dial == 4U){ tc->fltw = val; pc.cmd = CMD_SET_PARAM; pc.index = 10U; }
                else if (dial == 5U){ uint8_t hi = (val >> 3) & 0x0FU; tc->eq_freq_gain = (uint8_t)((hi << 4) | (tc->eq_freq_gain & 0x0FU)); pc.cmd = CMD_SET_PARAM; pc.index = 11U; pc.value = tc->eq_freq_gain; }
                else if (dial == 6U){ uint8_t lo = (val >> 3) & 0x0FU; tc->eq_freq_gain = (uint8_t)((tc->eq_freq_gain & 0xF0U) | lo); pc.cmd = CMD_SET_PARAM; pc.index = 11U; pc.value = tc->eq_freq_gain; }
                else                { uint8_t hi = (val >> 3) & 0x0FU; tc->am_depth_freq = (uint8_t)((hi << 4) | (tc->am_depth_freq & 0x0FU)); pc.cmd = CMD_SET_PARAM; pc.index = 12U; pc.value = tc->am_depth_freq; }
            } else if (page == 2U) {
                if (dial == 0U)      { tc->vol = val; pc.cmd = CMD_SET_PARAM; pc.index = 8U; }
                else if (dial == 1U) { tc->pan = (int8_t)((int32_t)val - 64); pc.cmd = CMD_SET_PARAM; pc.index = 9U; pc.value = (uint8_t)tc->pan; }
                else if (dial == 2U) { tc->lfo_speed = val; pc.cmd = CMD_SET_LFO; pc.index = 0U; }
                else if (dial == 3U) { tc->lfo_depth = (int8_t)((int32_t)val - 64); pc.cmd = CMD_SET_LFO; pc.index = 1U; pc.value = (uint8_t)tc->lfo_depth; }
                else if (dial == 4U) { uint8_t dp = (uint8_t)(((uint32_t)val * 12U) >> 7); if (dp > 11U) dp = 11U; tc->lfo_dest = (uint8_t)((tc->lfo_dest & 0xF0U) | dp); pc.cmd = CMD_SET_LFO; pc.index = 2U; pc.value = tc->lfo_dest; }
                else if (dial == 5U) { uint8_t wv = (uint8_t)(((uint32_t)val * 6U) >> 7); if (wv > 5U) wv = 5U; tc->lfo_shape_mode = (uint8_t)((wv << 4) | (tc->lfo_shape_mode & 0x0FU)); pc.cmd = CMD_SET_LFO; pc.index = 3U; pc.value = tc->lfo_shape_mode; }
                else if (dial == 6U) { tc->send_split = (uint8_t)(val >> 3) & 0x0FU; pc.cmd = CMD_SET_PARAM; pc.index = 13U; pc.value = tc->send_split; }
                else                 { uint8_t cg = (uint8_t)((val >> 5) & 3U); tc->flags = (uint8_t)((tc->flags & ~(0x07U << 1)) | (cg << 1)); }
            } else {
                pc.cmd = CMD_SET_MASTER; pc.track = 0xFFU;
                static const uint8_t k_mi[8] = { 0U, 1U, 4U, 7U, 2U, 3U, 8U, 9U };
                pc.index = k_mi[dial];
                if (dial == 0U) mc->echo_time = val;
                else if (dial == 1U) mc->echo_fb = val;
                else if (dial == 2U) mc->rbox_dec = val;
                else if (dial == 3U) mc->rbox_lev = val;
                else if (dial == 4U) mc->echo_filt = val;
                else if (dial == 5U) mc->echo_lvl = val;
                else if (dial == 6U) mc->dyn_thresh = val;
                else                 mc->dyn_ratio = val;
            }
            if (pc.cmd != 0U) (void)dsp_spsc_push_cmd(&g_md16.param_q, &pc);
            g_md16.ui.kit_dirty = 1U;
            if (trk == g_md16.ui.sel_track && page == g_md16.ui.knob_page) {
                g_md16.ui.dirty_dials |= (uint8_t)(1U << dial);
            }
        } else if (op == 0x21U && c.len >= 3U) {
            /* SET_MACHINE(trk, mach_id) */
            uint8_t trk = c.data[1] & 15U;
            uint8_t mid = c.data[2];
            if (mid < 27U) {
                g_md16.km.kit_live.tracks[trk].machine_id = mid;
                g_md16.ui.sel_track = trk;
                g_md16.ui.kit_dirty = 1U;
                md16_audition_track(trk);
                ui_mark_all_dirty(&g_md16.ui);
                md16_sx_send_track(port, trk);
            }
        } else if (op == 0x22U && c.len >= 4U) {
            /* SET_STEP(trk, step, val: 0=off, 1=on, 2=toggle) */
            uint8_t trk  = c.data[1] & 15U;
            uint8_t stp  = c.data[2] & 63U;
            uint8_t mode = c.data[3];
            Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
            uint64_t bit = 1ULL << stp;
            if (mode == 0U)      pat->trig[trk] &= ~bit;
            else if (mode == 1U) pat->trig[trk] |= bit;
            else                 pat->trig[trk] ^= bit;
            if (trk == g_md16.ui.sel_track) g_md16.ui.dirty_strips |= 0x3800U;
            md16_sx_send_track(port, trk);
        } else if (op == 0x23U && c.len >= 2U) {
            /* SET_KIT(kit_id) */
            md16_load_kit_slot(c.data[1] & 15U);
            md16_sx_send_global(port);
            md16_sx_send_master(port);
            md16_sx_send_track(port, g_md16.ui.sel_track);
        } else if (op == 0x24U && c.len >= 2U) {
            /* SET_PAT(pat_id) */
            sequencer_select_pattern_now(&g_md16.seq, c.data[1] & 15U);
            ui_mark_all_dirty(&g_md16.ui);
            md16_sx_send_global(port);
            md16_sx_send_track(port, g_md16.ui.sel_track);
        } else if (op == 0x25U && c.len >= 3U) {
            /* SET_BPM(hi7, lo7) */
            uint16_t nb = (uint16_t)(((uint16_t)(c.data[1] & 0x7FU) << 7) | (c.data[2] & 0x7FU));
            if (nb < 300U) nb = 300U;
            if (nb > 3000U) nb = 3000U;
            g_md16.seq.global_bpm_x10 = nb;
            g_md16.ui.dirty_strips |= 0x0003U;
        } else if (op == 0x26U && c.len >= 2U) {
            /* TRANSPORT / GLOBAL ACTION */
            uint8_t act = c.data[1];
            if (act == 0U)      sequencer_stop(&g_md16.seq);
            else if (act == 1U) sequencer_start(&g_md16.seq);
            else if (act == 2U) { (void)kit_reload_atomic(&g_md16.km, &g_md16.trig_q); g_md16.ui.kit_dirty = 0U; ui_toast(&g_md16.ui, "KIT RELOADED", 900U); }
            else if (act == 3U) { g_md16.km.kit_saved = g_md16.km.kit_live; g_md16.bank_kits[g_md16.km.active_kit_id & 15U] = g_md16.km.kit_live; g_md16.ui.kit_dirty = 0U; ui_toast(&g_md16.ui, "KIT SAVED", 900U); }
            else if (act == 4U) {
                g_md16.km.kit_saved = g_md16.km.kit_live;
                g_md16.bank_kits[g_md16.km.active_kit_id & 15U] = g_md16.km.kit_live;
                bool ok = bank_flash_save(g_md16.cur_bank, g_md16.bank_kits, g_md16.seq.patterns,
                                          g_md16.seq.song_rows, g_md16.seq.song_row_count,
                                          &g_md16.plocks, &g_md16.param_q, &g_md16.dsp.shared.xip_muted_ack);
                g_md16.ui.kit_dirty = ok ? 0U : 1U;
                ui_toast(&g_md16.ui, ok ? "FLASH SAVED!" : "FLASH ERR", 1100U);
            } else if (act == 5U) {
                sequencer_pattern_init(&g_md16.seq.patterns[g_md16.seq.cur_pat & 15U],
                                       g_md16.seq.patterns[g_md16.seq.cur_pat & 15U].master_len);
                ui_toast(&g_md16.ui, "PATTERN CLEARED", 900U);
            } else if (act == 6U) {
                uint8_t t = g_md16.ui.sel_track & 15U;
                g_md16.seq.patterns[g_md16.seq.cur_pat & 15U].trig[t] = 0ULL;
                ui_toast(&g_md16.ui, "TRACK CLEARED", 900U);
            } else if (act == 7U) {
                sequencer_song_enable(&g_md16.seq, g_md16.seq.song_mode_active == 0U);
            } else if (act == 8U) {
                md16_switch_bank((uint8_t)((g_md16.cur_bank + 3U) & 3U));
            } else if (act == 9U) {
                md16_switch_bank((uint8_t)((g_md16.cur_bank + 1U) & 3U));
            }
            ui_mark_all_dirty(&g_md16.ui);
            md16_sx_send_global(port);
            md16_sx_send_track(port, g_md16.ui.sel_track);
        } else if (op == 0x27U && c.len >= 3U) {
            /* TRACK_ACT(trk, mode: 0=mute, 1=solo, 2=audition, 3=select) */
            uint8_t trk = c.data[1] & 15U;
            uint8_t md  = c.data[2];
            if (md == 0U) {
                g_md16.seq.mute_mask ^= (uint16_t)(1U << trk);
                md16_sx_send_global(port);
            } else if (md == 1U) {
                uint16_t others = (uint16_t)(~(1U << trk));
                g_md16.seq.mute_mask = (g_md16.seq.mute_mask == others) ? 0U : others;
                md16_sx_send_global(port);
            } else if (md == 2U) {
                md16_audition_track(trk);
            } else if (md == 3U) {
                g_md16.ui.sel_track = trk;
                ui_mark_all_dirty(&g_md16.ui);
                md16_sx_send_global(port);
                md16_sx_send_track(port, trk);
            }
        } else if (op == 0x28U && c.len >= 3U) {
            /* SET_TRK_LEN(trk or 127=all, len 1..64) */
            uint8_t trk = c.data[1];
            uint8_t nl  = c.data[2];
            if (nl < 1U) nl = 1U;
            if (nl > 64U) nl = 64U;
            Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
            if (trk == 127U) {
                pat->master_len = nl;
                for (uint8_t t = 0U; t < 16U; ++t) pat->trk_len[t] = nl;
            } else {
                pat->trk_len[trk & 15U] = nl;
            }
            ui_mark_all_dirty(&g_md16.ui);
            md16_sx_send_track(port, g_md16.ui.sel_track);
        } else if (op == 0x29U && c.len >= 9U) {
            /* SET_KIT_NAME(8 ASCII chars): custom User Kit rename from iPhone Coach! */
            for (uint8_t i = 0U; i < 8U; ++i) {
                uint8_t ch = c.data[1U + i] & 0x7FU;
                g_md16.km.kit_live.name[i] = (ch >= 32U && ch < 127U) ? (char)ch : ' ';
            }
            g_md16.bank_kits[g_md16.km.active_kit_id & 15U] = g_md16.km.kit_live;
            g_md16.ui.kit_dirty = 1U;
            ui_toast(&g_md16.ui, "KIT RENAMED!", 900U);
            ui_mark_all_dirty(&g_md16.ui);
            md16_sx_send_global(port);
        } else if (op == 0x30U && c.len >= 4U) {
            /* ROM_BEGIN(slot, len_hi7, len_lo7): halt RAM-RC & prepare uw_buf */
            g_md16.dsp.shared.uw_rec.active = 0U;
            g_rom_slot   = c.data[1] & 15U;
            g_rom_wr_pos = 0U;
            ui_toast(&g_md16.ui, "ROM SAMPLE RX...", 1500U);
        } else if (op == 0x31U && c.len >= 3U) {
            /* ROM_CHUNK(hi4, lo4, ...): unpack 4-bit nibble pairs into uw_buf */
            for (uint8_t i = 1U; (uint8_t)(i + 1U) < c.len && g_rom_wr_pos < MD16_ROM_SLOT_SZ; i = (uint8_t)(i + 2U)) {
                uint8_t b = (uint8_t)(((c.data[i] & 0x0FU) << 4) | (c.data[i + 1U] & 0x0FU));
                g_md16.dsp.shared.uw_buf[g_rom_wr_pos++] = b;
            }
        } else if (op == 0x32U && c.len >= 2U) {
            /* ROM_COMMIT(slot): activate in RAM-PL & persist to 224 KB User Flash ROM */
            uint8_t sl = c.data[1] & 15U;
            g_md16.dsp.shared.uw_rec.active = 0U;
            g_md16.dsp.shared.uw_rec.valid_len = g_rom_wr_pos;
            bool ok = md16_rom_save_slot(sl, g_rom_wr_pos);
            ui_toast(&g_md16.ui, ok ? "ROM SLOT SAVED!" : "ROM RAM ONLY", 1400U);
            uint8_t ack[8] = { 0xF0U, 0x7DU, 0x4DU, 0x44U, 0x14U, sl, ok ? 1U : 0U, 0xF7U };
            md16_sx_send(port, ack, sizeof(ack));
        } else if (op == 0x33U && c.len >= 2U) {
            /* ROM_LOAD(slot): recall persisted User Flash ROM slot into RAM-PL */
            uint8_t sl = c.data[1] & 15U;
            g_md16.dsp.shared.uw_rec.active = 0U;
            bool ok = md16_rom_load_slot(sl);
            ui_toast(&g_md16.ui, ok ? "ROM SLOT LOADED" : "ROM SLOT EMPTY", 1100U);
            if (ok) md16_audition_track(g_md16.ui.sel_track);
            uint8_t ack[8] = { 0xF0U, 0x7DU, 0x4DU, 0x44U, 0x14U, sl, ok ? 2U : 0U, 0xF7U };
            md16_sx_send(port, ack, sizeof(ack));
        }
    }

    /* 5. Push live physical button/key/mode changes to Big-Screen Zsh Workflow Lead */
    if (g_sx_connected) {
        uint32_t sig = (st.buttons & 0x3FFFU) |
                       ((uint32_t)(g_md16.ui.held_step & 0x7FU) << 14) |
                       ((uint32_t)(g_md16.input.b2_held & 1U) << 21) |
                       ((uint32_t)(g_md16.input.b9_held & 1U) << 22) |
                       ((uint32_t)(g_md16.ui.pat_mode & 1U) << 23) |
                       ((uint32_t)(g_md16.ui.mute_mode & 1U) << 24) |
                       ((uint32_t)(g_md16.ui.pad_mode & 1U) << 25) |
                       ((uint32_t)(g_md16.ui.chromatic_on & 1U) << 26) |
                       ((uint32_t)(g_md16.ui.view_mode & 7U) << 27) |
                       ((uint32_t)(g_md16.ui.knob_page & 3U) << 30);
        if (sig != g_sx_prev_sig) {
            g_sx_prev_sig = sig;
            md16_sx_send_panel(g_sx_last_port, st.buttons);
        }
    }

    /* 5b. Restore momentary DJ Tempo Nudge & emit 24-PPQN MIDI Clock Out if enabled */
    {
        uint32_t now_ms = fm1_hal_millis();
        if (g_nudge_until != 0U && (int32_t)(now_ms - g_nudge_until) >= 0) {
            g_md16.seq.global_bpm_x10 = g_nudge_base;
            g_nudge_until = 0U;
            g_md16.ui.dirty_strips |= 0x0003U;
        }
        if (g_md16.ui.midi_clk_out) {
            uint8_t play = g_md16.seq.playing & 1U;
            if (play && !g_clk_was_play) {
                uint8_t b = 0xFAU; (void)fm1_midi_send(&b, 1U);
                g_clk_last_ms = now_ms; g_clk_acc_us = 0U;
            } else if (!play && g_clk_was_play) {
                uint8_t b = 0xFCU; (void)fm1_midi_send(&b, 1U);
            }
            g_clk_was_play = play;
            if (play) {
                uint32_t dt_ms = now_ms - g_clk_last_ms;
                g_clk_last_ms = now_ms;
                if (dt_ms < 200U) {
                    g_clk_acc_us += dt_ms * 1000U;
                    uint32_t bpm10 = g_md16.seq.global_bpm_x10 ? g_md16.seq.global_bpm_x10 : 1200U;
                    uint32_t tick_us = 25000000U / bpm10; /* 60e6 / (bpm * 24) */
                    uint8_t sent = 0U;
                    while (g_clk_acc_us >= tick_us && sent < 4U) {
                        g_clk_acc_us -= tick_us;
                        uint8_t b = 0xF8U; (void)fm1_midi_send(&b, 1U);
                        sent++;
                    }
                }
            }
        } else {
            g_clk_was_play = g_md16.seq.playing & 1U;
        }
    }

    /* 6. Advance wrap-safe sequencer clock & flush dirty 240x240 TFT strips */
    md16_app_core0_poll(&g_md16);

    /* 5. Update 16 white-key LEDs (offset +14: solid ON/OFF, zero flicker) */
    if (!g_md16.ui.chromatic_on) {
        const Pattern *pat = &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U];
        uint8_t trk = g_md16.ui.sel_track & 15U;
        uint8_t page_off = (uint8_t)((g_md16.ui.step_page & 3U) * 16U);
        uint16_t key_mask = 0U;
        if (g_md16.input.shift_held) {
            /* While SHIFT held, white keys illuminate active track (or active bank in PAT mode) */
            key_mask = g_md16.ui.pat_mode ? (uint16_t)(1U << (g_md16.cur_bank & 3U))
                                           : (uint16_t)(1U << trk);
        } else if (g_md16.ui.pat_mode) {
            key_mask = (uint16_t)(1U << (g_md16.seq.cur_pat & 15U));
            for (uint8_t c = 0U; c < g_md16.seq.chain_len && c < 16U; ++c) {
                key_mask |= (uint16_t)(1U << (g_md16.seq.chain[c].pat_id & 15U));
            }
        } else if (g_md16.ui.mute_mode) {
            key_mask = (uint16_t)(~g_md16.seq.mute_mask);
        } else if (g_md16.ui.pad_mode && g_md16.ui.edit_submode == UI_EDIT_TRIG) {
            key_mask = (uint16_t)((1U << trk) | g_md16.dsp.vu_peak_mask);
        } else {
            uint64_t grid_bits = (g_md16.ui.edit_submode == UI_EDIT_ACCENT) ? pat->accent[trk] :
                                 (g_md16.ui.edit_submode == UI_EDIT_SLIDE)  ? pat->slide[trk] :
                                 (g_md16.ui.edit_submode == UI_EDIT_SWING)  ? pat->swing_mask :
                                                                              pat->trig[trk];
            key_mask = (uint16_t)((grid_bits >> page_off) & 0xFFFFU);
            if (g_md16.seq.playing) {
                uint8_t cur_s = g_md16.seq.trk_step[trk];
                if (cur_s >= page_off && cur_s < page_off + 16U) {
                    key_mask ^= (uint16_t)(1U << (cur_s - page_off));
                }
            }
        }
        if (key_mask != g_prev_step_leds) {
            for (uint8_t s = 0; s < 16U; ++s) {
                if (((key_mask ^ g_prev_step_leds) >> s) & 1U) {
                    fm1_led_set((unsigned)g_white_key_bit[s] + 14U, (key_mask >> s) & 1U);
                }
            }
            g_prev_step_leds = key_mask;
        }
    }

    /* 6. Update 14 physical panel button LEDs (indices 0..13):
     *    ALL menu buttons stay backlit ON so silkscreen labels are easy to read;
     *    the currently active / selected button(s) turn OFF to stand out! */
    uint16_t active_mask = 0U;
    if (g_md16.input.shift_held) {
        active_mask |= (1U << FM1_BTN_GLO);
    } else {
        if (g_md16.seq.playing)                                    active_mask |= (1U << FM1_BTN_PLAY);
        if (!g_md16.ui.pad_mode || g_md16.ui.live_rec_on)          active_mask |= (1U << FM1_BTN_REC);
        if (g_md16.ui.ctrl_all_on)                                 active_mask |= (1U << FM1_BTN_ARP);
        if (g_md16.ui.pat_mode || g_md16.ui.view_mode == UI_VIEW_SONG) active_mask |= (1U << FM1_BTN_SEQ);
        if (g_md16.ui.view_mode == UI_VIEW_GLOBAL)                 active_mask |= (1U << FM1_BTN_EDIT);
        if (g_md16.ui.kit_dirty)                                   active_mask |= (1U << FM1_BTN_SAVE);
        if (g_md16.ui.knob_page == 0U)                             active_mask |= (1U << FM1_BTN_SCL);
        if (g_md16.ui.knob_page == 1U)                             active_mask |= (1U << FM1_BTN_ENV);
        if (g_md16.ui.knob_page == 2U)                             active_mask |= (1U << FM1_BTN_LFO);
        if (g_md16.ui.knob_page == 3U || g_md16.ui.edit_submode != UI_EDIT_TRIG) active_mask |= (1U << FM1_BTN_FX);
    }
    uint16_t btn_mask = (uint16_t)((~active_mask) & 0x3FFFU);
    if (btn_mask != g_prev_btn_leds) {
        for (uint8_t b = 0; b < 14U; ++b) {
            if (((btn_mask ^ g_prev_btn_leds) >> b) & 1U) {
                fm1_led_set(b, (btn_mask >> b) & 1U);
            }
        }
        g_prev_btn_leds = btn_mask;
    }
}

/* Official libfm1_engine.a control-task entry points */
void groove_screen_init(void)    { md16_fm1_init(); }
void groove_screen_control(void) { md16_fm1_control_poll(); }
void groove_screen_mmc(unsigned command) {
    if (command == 2U) sequencer_start(&g_md16.seq);
    else if (command == 1U) sequencer_stop(&g_md16.seq);
}
void fm1_app_midi_received(unsigned source, const uint8_t *message, size_t bytes) {
    (void)source;
    if (!message || bytes == 0U) return;
    if (bytes == 1U && message[0] >= 0xF8U) {
        if (midi_router_rx_realtime(&g_md16.midi, message[0])) {
            sequencer_advance_step(&g_md16.seq);
        }
        return;
    }
    /* Incoming USB/TRS/BLE MIDI Note-On: trigger Tracks 1-16 (notes 36..51) or POLY synth */
    if (bytes >= 3U && (message[0] & 0xF0U) == 0x90U && message[2] > 0U) {
        uint8_t note = message[1] & 0x7FU;
        uint8_t vel  = message[2] & 0x7FU;
        if (g_md16.ui.chromatic_on) {
            TriggerEvent ev;
            uint8_t trk = g_md16.ui.sel_track & 15U;
            kit_eval_step_params(&g_md16.km, &g_md16.plocks,
                                 &g_md16.seq.patterns[g_md16.seq.cur_pat & 15U],
                                 g_md16.seq.cur_pat & 15U, trk, 0U,
                                 &ev, NULL, NULL, NULL, NULL);
            ev.type      = EVT_NOTE_ON;
            ev.track     = (uint8_t)(0x80U | trk);
            ev.params[0] = note;
            ev.velocity  = vel;
            (void)dsp_spsc_push_trig(&g_md16.trig_q, &ev);
        } else if (note >= 36U && note < 52U) {
            md16_audition_track((uint8_t)(note - 36U));
        }
        return;
    }
    /* Incoming USB/TRS/BLE MIDI CC -> Active Track Knobs, Filter, Vol, Pan & Master FX */
    if (bytes >= 3U && (message[0] & 0xF0U) == 0xB0U) {
        uint8_t cc  = message[1] & 0x7FU;
        uint8_t val = message[2] & 0x7FU;
        uint8_t trk = g_md16.ui.sel_track & 15U;
        TrackConfig *tc = &g_md16.km.kit_live.tracks[trk];
        ParamCmd pc;
        memset(&pc, 0, sizeof(pc));
        pc.track = trk;
        pc.value = val;
        if (cc >= 16U && cc <= 23U) {
            uint8_t p = (uint8_t)(cc - 16U);
            tc->params[p] = val; pc.cmd = CMD_SET_PARAM; pc.index = p;
        } else if (cc == 1U || cc == 74U) {
            tc->params[6] = val; pc.cmd = CMD_SET_PARAM; pc.index = 6U;
        } else if (cc == 71U) {
            tc->fltw = val; pc.cmd = CMD_SET_PARAM; pc.index = 10U;
        } else if (cc == 7U) {
            tc->vol = val; pc.cmd = CMD_SET_PARAM; pc.index = 8U;
        } else if (cc == 10U) {
            tc->pan = (int8_t)((int32_t)val - 64); pc.cmd = CMD_SET_PARAM; pc.index = 9U; pc.value = (uint8_t)tc->pan;
        } else if (cc == 91U) {
            g_md16.km.kit_live.master.rbox_lev = val; pc.cmd = CMD_SET_MASTER; pc.track = 0xFFU; pc.index = 7U;
        } else if (cc == 94U) {
            g_md16.km.kit_live.master.echo_lvl = val; pc.cmd = CMD_SET_MASTER; pc.track = 0xFFU; pc.index = 3U;
        }
        if (pc.cmd != 0U) {
            (void)dsp_spsc_push_cmd(&g_md16.param_q, &pc);
            g_md16.ui.kit_dirty = 1U;
            g_md16.ui.dirty_dials = 0x0FFFU;
        }
    }
}
void fm1_app_sysex(const uint8_t *message, size_t bytes) {
    /* MD-16 Companion SysEx frame: F0 7D 4D 44 <op> [args...] F7 */
    if (!message || bytes < 6U) return;
    if (message[0] != 0xF0U || message[1] != 0x7DU ||
        message[2] != 0x4DU || message[3] != 0x44U) return;
    uint8_t next = (uint8_t)((g_sx_wr + 1U) % MD16_SX_Q_CAP);
    if (next == g_sx_rd) return; /* Queue full; drop gracefully */
    size_t plen = bytes - 5U; /* Exclude F0 7D 4D 44 and trailing F7 */
    if (plen > MD16_SX_MAX) plen = MD16_SX_MAX;
    g_sx_q[g_sx_wr].port = (uint8_t)fm1_midi_input_source();
    g_sx_q[g_sx_wr].len  = (uint8_t)plen;
    for (size_t i = 0U; i < plen; ++i) g_sx_q[g_sx_wr].data[i] = message[4U + i];
    g_sx_wr = next;
    fm1_control_request();
}

/* Minimal libfm1_engine.a compatibility stubs (MD-16 owns DSP/seq/storage) */
MD16_AT_RAM unsigned groove_midi_mode(unsigned track) { (void)track; return 0U; }
MD16_AT_RAM void groove_midi_note(unsigned track, unsigned note, unsigned velocity) {
    (void)track; (void)note; (void)velocity;
}
MD16_AT_RAM void groove_midi_track_reset(unsigned track) { (void)track; }
MD16_AT_RAM void groove_midi_transport(unsigned owner, uint8_t status) { (void)owner; (void)status; }
MD16_AT_RAM void groove_midi_clock(unsigned owner, unsigned tempo) { (void)owner; (void)tempo; }
MD16_AT_RAM void groove_fm_program(uint8_t patch[156], unsigned program) {
    (void)program;
    if (patch) {
        for (unsigned i = 0U; i < 156U; ++i) patch[i] = 0U;
    }
}
void groove_midi_init(void) {}
void groove_midi_clock_reset(void) {}
void groove_midi_poll(void) {}
void groove_fm_library_init(void) {}
void groove_samples_init(void) {}
void groove_samples_poll(void) {}
void groove_project_init(void) {}
void groove_project_poll(void) {}
void groove_project_name(char name[13]) {
    if (!name) return;
    static const char k_name[] = "MD-16";
    for (unsigned i = 0U; i < sizeof(k_name); ++i) name[i] = k_name[i];
}
struct groove_project;
struct groove_project *groove_project_scratch(void) { return NULL; }
void groove_transfer_init(void) {}
void groove_transfer_poll(void) {}

/* Minimal bounds-checked snprintf for AC791N (fm1_open libc.a omits snprintf) */
#include <stdarg.h>
int snprintf(char *dst, size_t cap, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    size_t pos = 0U;
    for (const char *p = fmt; p && *p; ++p) {
        if (*p != '%') {
            if (dst && cap > 0U && pos + 1U < cap) dst[pos] = *p;
            ++pos;
            continue;
        }
        ++p;
        char pad = ' ';
        if (*p == '0') { pad = '0'; ++p; }
        unsigned width = 0U;
        while (*p >= '0' && *p <= '9') {
            width = width * 10U + (unsigned)(*p - '0');
            ++p;
        }
        if (*p == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "";
            size_t len = 0U;
            while (s[len]) ++len;
            while (width > len) {
                if (dst && cap > 0U && pos + 1U < cap) dst[pos] = pad;
                ++pos; --width;
            }
            for (size_t i = 0U; i < len; ++i) {
                if (dst && cap > 0U && pos + 1U < cap) dst[pos] = s[i];
                ++pos;
            }
        } else if (*p == 'u' || *p == 'd') {
            char tmp[16];
            unsigned n = 0U;
            int neg = 0;
            unsigned val = 0U;
            if (*p == 'd') {
                int v = va_arg(ap, int);
                if (v < 0) { neg = 1; val = (unsigned)(-(v + 1)) + 1U; }
                else val = (unsigned)v;
            } else {
                val = va_arg(ap, unsigned);
            }
            do {
                tmp[n++] = (char)('0' + (val % 10U));
                val /= 10U;
            } while (val != 0U && n < sizeof(tmp));
            if (neg && n < sizeof(tmp)) tmp[n++] = '-';
            while (width > n) {
                if (dst && cap > 0U && pos + 1U < cap) dst[pos] = pad;
                ++pos; --width;
            }
            while (n > 0U) {
                if (dst && cap > 0U && pos + 1U < cap) dst[pos] = tmp[--n];
                ++pos;
            }
        } else if (*p == '%') {
            if (dst && cap > 0U && pos + 1U < cap) dst[pos] = '%';
            ++pos;
        } else if (*p == '\0') {
            break;
        }
    }
    if (dst && cap > 0U) dst[pos < cap ? pos : (cap - 1U)] = '\0';
    va_end(ap);
    return (int)pos;
}
#endif
