/**
 * @file app_main.h
 * @brief Top-level MD-16 firmware application container (Core 0 + Core 1 bridge).
 */
#ifndef MD16_APP_MAIN_H
#define MD16_APP_MAIN_H

#include "hal/fm1_hal.h"
#include "dsp/dsp_engine.h"
#include "seq/sequencer.h"
#include "ui/ui_views.h"
#include "ui/input_map.h"
#include "storage/bank_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    Kit         bank_kits[16];
    KitManager  km;
    PLockStore  plocks;
    TriggerSPSC trig_q;
    ParamSPSC   param_q;
    MidiRouter  midi;
    Sequencer   seq;
    DspEngine   dsp;
    UiState     ui;
    InputState  input;
    uint8_t     cur_bank;
    uint8_t     ms_phase;  /* 0..9 Bresenham cadence for exact 44.1 samples/ms */
    uint32_t    last_ms;   /* Wrap-safe fm1_hal_millis() anchor for control-task poll */
} Md16App;

void md16_app_init(Md16App *app);
void md16_app_core0_tick_1ms(Md16App *app);
void md16_app_core0_poll(Md16App *app);
void md16_app_core1_audio_block(Md16App *app, int16_t *out_interleaved_stereo_128);

#ifdef __cplusplus
}
#endif

#endif /* MD16_APP_MAIN_H */
