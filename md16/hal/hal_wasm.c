/**
 * @file hal_wasm.c
 * @brief Full live Md16App Emscripten WASM bridge (WebAudio + 240x240 RGB565 Canvas).
 */
#include "fm1_hal.h"
#include "../app_main.h"
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define MD16_WASM_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define MD16_WASM_EXPORT
#endif

static Md16App  g_app;
static int16_t  g_pcm128[MD16_HW_BLOCK_FRAMES * 2U];
static uint32_t g_rgba_fb[MD16_TFT_WIDTH * MD16_TFT_HEIGHT];
static uint32_t g_wasm_ms = 0U;

/* Override TFT blit & millis for browser Canvas + sample-derived clock */
void fm1_hal_init(void) {
    memset(g_rgba_fb, 0, sizeof(g_rgba_fb));
}

uint32_t fm1_hal_millis(void) {
    return g_wasm_ms;
}

void fm1_hal_dcache_clean(const void *addr, size_t len) { (void)addr; (void)len; }
void fm1_hal_dcache_invalidate(void *addr, size_t len) { (void)addr; (void)len; }

static uint8_t g_wasm_flash[MD16_FLASH_BANK_COUNT * 2U * MD16_FLASH_BANK_BYTES];
uint32_t fm1_hal_flash_size(void) { return (uint32_t)sizeof(g_wasm_flash); }
bool fm1_hal_flash_read(uint32_t off, void *dst, size_t len) {
    if (len > sizeof(g_wasm_flash) || off > sizeof(g_wasm_flash) - len) return false;
    memcpy(dst, &g_wasm_flash[off], len);
    return true;
}
bool fm1_hal_flash_erase_sector(uint32_t off) {
    uint32_t a = off & ~(MD16_FLASH_SECTOR_BYTES - 1U);
    if (a >= sizeof(g_wasm_flash)) return false;
    memset(&g_wasm_flash[a], 0xFF, MD16_FLASH_SECTOR_BYTES);
    return true;
}
bool fm1_hal_flash_write_page(uint32_t off, const void *src, size_t len) {
    if (len > sizeof(g_wasm_flash) || off > sizeof(g_wasm_flash) - len) return false;
    memcpy(&g_wasm_flash[off], src, len);
    return true;
}

void fm1_hal_tft_blit_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *rgb565) {
    if (!rgb565 || x >= MD16_TFT_WIDTH || y >= MD16_TFT_HEIGHT) return;
    for (uint16_t r = 0U; r < h && (uint16_t)(y + r) < MD16_TFT_HEIGHT; ++r) {
        uint32_t *dst = &g_rgba_fb[(uint32_t)(y + r) * MD16_TFT_WIDTH + x];
        const uint16_t *src = &rgb565[(uint32_t)r * w];
        for (uint16_t c = 0U; c < w && (uint16_t)(x + c) < MD16_TFT_WIDTH; ++c) {
            uint16_t p = src[c];
            uint32_t R = ((p >> 11) & 0x1FU) << 3;
            uint32_t G = ((p >>  5) & 0x3FU) << 2;
            uint32_t B = ( p        & 0x1FU) << 3;
            dst[c] = 0xFF000000U | (B << 16) | (G << 8) | R;
        }
    }
}

void fm1_hal_tft_blit_strip(uint16_t y, uint16_t h, const uint16_t *rgb565) {
    fm1_hal_tft_blit_rect(0U, y, MD16_TFT_WIDTH, h, rgb565);
}

void fm1_hal_midi_send(uint8_t status, uint8_t d1, uint8_t d2) {
    (void)status; (void)d1; (void)d2;
}

MD16_WASM_EXPORT void md16_wasm_init(void) {
    memset(g_wasm_flash, 0xFF, sizeof(g_wasm_flash));
    g_wasm_ms = 0U;
    md16_app_init(&g_app);

    /* Seed a playable 16-track Machinedrum factory pattern on Pattern 0 */
    Pattern *p = &g_app.seq.patterns[0];
    p->trig[0]  = 0x1111ULL; /* TRX-BD */
    p->trig[1]  = 0x1010ULL; /* TRX-SD */
    p->trig[5]  = 0x4010ULL; /* TRX-CP */
    p->trig[6]  = 0x0408ULL; /* TRX-RS */
    p->trig[8]  = 0xAAAAULL; /* TRX-CH */
    p->trig[9]  = 0x0404ULL; /* TRX-OH */
    p->trig[12] = 0x2249ULL; /* PI-MODAL */
    p->trig[13] = 0x8020ULL; /* PI-KS */
    p->trig[14] = 0x0100ULL; /* E12-ROM */
    plock_set(&g_app.plocks, 0, 12, 0, PL_P1_0, 42U);
    plock_set(&g_app.plocks, 0, 12, 3, PL_P1_0, 64U);
    plock_set(&g_app.plocks, 0, 12, 6, PL_P1_0, 86U);
    plock_set(&g_app.plocks, 0, 12, 9, PL_P1_0, 54U);
    ui_mark_all_dirty(&g_app.ui);
    ui_render_dirty_strips(&g_app.ui, &g_app.seq);
}

MD16_WASM_EXPORT int16_t *md16_wasm_render_128(void) {
    /* Advance sequencer by exact 128 samples (~2.902 ms) + render 128 stereo frames */
    sequencer_advance_samples(&g_app.seq, MD16_HW_BLOCK_FRAMES);
    md16_app_core1_audio_block(&g_app, g_pcm128);
    g_wasm_ms += 3U;
    g_app.ui.vu_peak_mask = g_app.dsp.vu_peak_mask;
    uint8_t cs = g_app.seq.trk_step[g_app.ui.sel_track];
    if (cs != g_app.ui.last_step || g_app.seq.cur_pat != g_app.ui.last_pat ||
        g_app.seq.playing != g_app.ui.last_playing || g_app.ui.vu_peak_mask != g_app.ui.last_vu) {
        g_app.ui.last_step    = cs;
        g_app.ui.last_pat     = g_app.seq.cur_pat;
        g_app.ui.last_playing = g_app.seq.playing;
        g_app.ui.last_vu      = g_app.ui.vu_peak_mask;
        ui_mark_all_dirty(&g_app.ui);
    }
    ui_render_dirty_strips(&g_app.ui, &g_app.seq);
    return g_pcm128;
}

MD16_WASM_EXPORT uint32_t *md16_wasm_fb_ptr(void) { return g_rgba_fb; }
MD16_WASM_EXPORT void md16_wasm_play_toggle(void) {
    input_on_button(&g_app.input, &g_app.ui, &g_app.seq, BTN_PLAY, true);
    ui_render_dirty_strips(&g_app.ui, &g_app.seq);
}
MD16_WASM_EXPORT void md16_wasm_select_track(uint8_t trk) {
    if (trk < 16U) {
        g_app.ui.sel_track = trk;
        TriggerEvent ev;
        kit_eval_step_params(&g_app.km, &g_app.plocks, &g_app.seq.patterns[g_app.seq.cur_pat],
                             g_app.seq.cur_pat, trk, 0U, &ev, NULL, NULL, NULL, NULL);
        dsp_spsc_push_trig(&g_app.trig_q, &ev);
        ui_mark_all_dirty(&g_app.ui);
        ui_render_dirty_strips(&g_app.ui, &g_app.seq);
    }
}
MD16_WASM_EXPORT void md16_wasm_toggle_step(uint8_t step) {
    if (step < 16U) {
        input_on_white_key(&g_app.input, &g_app.ui, &g_app.seq, step, true);
        input_on_white_key(&g_app.input, &g_app.ui, &g_app.seq, step, false);
        ui_render_dirty_strips(&g_app.ui, &g_app.seq);
    }
}
MD16_WASM_EXPORT void md16_wasm_knob(uint8_t idx, int8_t delta) {
    input_on_knob(&g_app.input, &g_app.ui, &g_app.seq, idx, delta);
    ui_render_dirty_strips(&g_app.ui, &g_app.seq);
}
MD16_WASM_EXPORT void md16_wasm_ctrl_all(uint8_t on) {
    input_on_black_key(&g_app.input, &g_app.ui, &g_app.seq, 9U, on != 0U);
    ui_render_dirty_strips(&g_app.ui, &g_app.seq);
}
MD16_WASM_EXPORT void md16_wasm_reload_kit(void) {
    kit_reload_atomic(&g_app.km, &g_app.trig_q);
    ui_mark_all_dirty(&g_app.ui);
    ui_render_dirty_strips(&g_app.ui, &g_app.seq);
}
MD16_WASM_EXPORT void md16_wasm_cycle_page(void) {
    input_on_button(&g_app.input, &g_app.ui, &g_app.seq, BTN_EDIT, true);
    ui_render_dirty_strips(&g_app.ui, &g_app.seq);
}
MD16_WASM_EXPORT uint32_t md16_wasm_get_step_mask(uint8_t trk) {
    return (uint32_t)(g_app.seq.patterns[g_app.seq.cur_pat].trig[trk & 15U] & 0xFFFFULL);
}
MD16_WASM_EXPORT uint8_t md16_wasm_get_param(uint8_t trk, uint8_t idx) {
    return g_app.km.kit_live.tracks[trk & 15U].params[idx & 7U];
}
MD16_WASM_EXPORT uint8_t md16_wasm_get_playhead(void) {
    return g_app.seq.playing ? (g_app.seq.trk_step[g_app.ui.sel_track] & 15U) : 0xFFU;
}
