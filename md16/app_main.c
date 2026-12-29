/**
 * @file app_main.c
 * @brief Unified Core 0 / Core 1 MD-16 entry points ready for m-vave/fm1_open integration.
 */
#include "app_main.h"
#include <string.h>

void md16_app_init(Md16App *app) {
    memset(app, 0, sizeof(*app));
    fm1_hal_init();
    plock_init(&app->plocks);
    kit_manager_init(&app->km);
    for (uint8_t i = 0; i < 16U; ++i) {
        kit_init_preset(&app->bank_kits[i], i);
    }
    midi_router_init(&app->midi);
    dsp_engine_init(&app->dsp, &app->km, &app->trig_q, &app->param_q);
    sequencer_init(&app->seq, &app->km, &app->plocks, &app->trig_q, &app->param_q, &app->midi);
    app->seq.bank_kits = app->bank_kits;
    ui_init(&app->ui);
    app->ui.scope_buf = app->dsp.scope_buf;
    app->ui.scope_wr  = &app->dsp.scope_wr;
    input_init(&app->input);
    app->last_ms = fm1_hal_millis();

    /* Attempt to restore Bank A from Flash if previously saved; otherwise load starter grooves */
    if (bank_flash_load(0U, app->bank_kits, app->seq.patterns, app->seq.song_rows,
                        &app->seq.song_row_count, &app->plocks)) {
        uint8_t init_kid = app->seq.patterns[0].kit_id & 0x0FU;
        app->km.kit_saved     = app->bank_kits[init_kid];
        app->km.kit_live      = app->bank_kits[init_kid];
        app->km.active_kit_id = init_kid;
        kit_reload_atomic(&app->km, &app->trig_q);
    } else {
        /* Clean blank boot: all 16 patterns & Song Mode empty, 120.0 BPM,
         * while keeping all 8 Factory Kits (K01-K08) + 8 User Kits (K09-K16) ready! */
        app->km.kit_saved           = app->bank_kits[0];
        app->km.kit_live            = app->bank_kits[0];
        app->km.kit_audio_shadow[0] = app->bank_kits[0];
        app->km.kit_audio_shadow[1] = app->bank_kits[0];
        app->km.active_kit_id       = 0U;
        app->seq.global_bpm_x10     = 1200U; /* Clean 120.0 BPM default */
    }
}

static void md16_core0_step_1ms_no_blit(Md16App *app) {
    /* Exact 44.1 samples/ms cadence (45 every 10th ms, 44 otherwise -> 44,100 Hz) */
    uint32_t nsamp = (app->ms_phase == 0U) ? 45U : 44U;
    app->ms_phase = (uint8_t)((app->ms_phase + 1U) % 10U);
    sequencer_advance_samples(&app->seq, nsamp);

    /* Machinedrum boot intro splash animation (~1.2s on power-on) */
    if (app->ui.splash_ticks > 0U) {
        app->ui.splash_ticks--;
        if (app->ui.splash_ticks == 1080U || app->ui.splash_ticks == 0U) {
            ui_mark_all_dirty(&app->ui);
        } else if (app->ui.splash_ticks < 1080U && (app->ui.splash_ticks % 60U) == 0U) {
            app->ui.dirty_strips |= 0x1800U; /* Strips 11..12: sweeping boot progress bar */
        }
    }

    /* Non-blocking toast countdown in Strips 13..14 */
    if (app->ui.toast_ticks > 0U) {
        app->ui.toast_ticks--;
        if (app->ui.toast_ticks == 0U) {
            app->ui.dirty_strips |= 0x6000U;
        }
    }
}

static void md16_core0_sync_ui_dirty(Md16App *app) {
    app->ui.vu_peak_mask = app->dsp.vu_peak_mask;
    uint8_t cur_step = app->seq.trk_step[app->ui.sel_track];
    if (app->seq.cur_pat != app->ui.last_pat || app->seq.playing != app->ui.last_playing) {
        app->ui.last_pat     = app->seq.cur_pat;
        app->ui.last_playing = app->seq.playing;
        app->ui.last_step    = cur_step;
        app->ui.last_vu      = app->ui.vu_peak_mask;
        ui_mark_all_dirty(&app->ui);
    } else if (cur_step != app->ui.last_step) {
        app->ui.last_step = cur_step;
        /* Step-grid strips (y=188..213 -> strips 11..13) */
        if (app->ui.view_mode == UI_VIEW_MAIN) {
            app->ui.dirty_strips |= 0x3800U;
        }
    } else if (app->ui.vu_peak_mask != app->ui.last_vu) {
        app->ui.last_vu = app->ui.vu_peak_mask;
        if (app->ui.view_mode == UI_VIEW_MATRIX) {
            ui_mark_all_dirty(&app->ui);
        } else if (app->ui.view_mode == UI_VIEW_MAIN && !app->ui.shift_held && app->ui.toast_ticks == 0U) {
            app->ui.dirty_strips |= 0x6000U; /* Strips 13..14 VU footer */
        }
    }
}

void md16_app_core0_tick_1ms(Md16App *app) {
    md16_core0_step_1ms_no_blit(app);
    md16_core0_sync_ui_dirty(app);
    ui_render_dirty_strips(&app->ui, &app->seq);
}

void md16_app_core0_poll(Md16App *app) {
    /* Advance sequencer clock cleanly FIRST (never slowed by SPI TFT blits!) */
    uint32_t now = fm1_hal_millis();
    uint32_t dt  = now - app->last_ms;
    if (dt > 0U) {
        if (dt > 100U) dt = 100U; /* Generous catch-up cap so tempo never drags */
        app->last_ms = now;
        for (uint32_t i = 0U; i < dt; ++i) {
            md16_core0_step_1ms_no_blit(app);
        }
        md16_core0_sync_ui_dirty(app);
    }
    /* Budgeted TFT flush: fast single-dial/scope sub-rects first, then up to 2 strips */
    static uint8_t scope_div = 0U;
    if (dt > 0U && app->ui.view_mode == UI_VIEW_MAIN && !app->ui.shift_held &&
        (app->seq.playing || app->dsp.active_voice_count > 0U)) {
        scope_div = (uint8_t)(scope_div + (uint8_t)dt);
        if (scope_div >= 40U) {
            scope_div = 0U;
            app->ui.scope_dirty = 1U;
        }
    }
    if (app->ui.dirty_dials != 0U || app->ui.scope_dirty != 0U) {
        ui_render_fast_subrects(&app->ui, &app->seq);
    }
    if (app->ui.dirty_strips != 0U) {
        ui_render_dirty_strips_budget(&app->ui, &app->seq, 2U);
    }
}

MD16_AT_RAM void md16_app_core1_audio_block(Md16App *app, int16_t *out_interleaved_stereo_128) {
    /* Official fm1_block.h FM1_BLOCK_FRAMES = 128 stereo frames = two 64-sample sub-blocks */
    dsp_engine_process_block(&app->dsp, out_interleaved_stereo_128);
    dsp_engine_process_block(&app->dsp, out_interleaved_stereo_128 + (MD16_BLOCK_SIZE * 2U));
}
