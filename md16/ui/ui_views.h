/**
 * @file ui_views.h
 * @brief 240x240 RGB565 16-line partial-DMA TFT renderer (zero full-framebuffer SRAM).
 */
#ifndef MD16_UI_VIEWS_H
#define MD16_UI_VIEWS_H

#include <stdint.h>
#include <stdbool.h>
#include "../hal/fm1_hal.h"
#include "../seq/sequencer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_VIEW_MAIN   = 0, /* Sequencer Grid + Authentic 8-Dial (A-D / E-H) View */
    UI_VIEW_MATRIX = 1, /* 16-Track Mixer / Mute / Ctrl-All Lock Matrix */
    UI_VIEW_MASTER = 2, /* RHYTHM ECHO + RBOX + DYNAMIX Overview */
    UI_VIEW_SONG   = 3, /* Machinedrum Song Mode Editor */
    UI_VIEW_GLOBAL = 4  /* Global / System Config View */
} UiViewMode;

typedef enum {
    UI_EDIT_TRIG   = 0,
    UI_EDIT_ACCENT = 1,
    UI_EDIT_SLIDE  = 2,
    UI_EDIT_SWING  = 3
} UiEditSubmode;

typedef struct {
    uint8_t  view_mode;     /* UiViewMode */
    uint8_t  sel_track;     /* 0..15 */
    uint8_t  knob_page;     /* 0=SYNTH, 1=TRK FX, 2=ROUTING, 3=MASTER */
    uint8_t  knob_row;      /* 0=TOP (A-D), 1=BOT (E-H), 2=MST (I-L) half-knob row */
    uint8_t  global_page;   /* 0=QUICK 1/3, 1=MASTER 2/3, 2=TOOLS 3/3 */
    uint8_t  euclid_hits;   /* 0..16 Euclidean rhythm hits for active track */
    uint8_t  midi_clk_out;  /* 1=Send 24-PPQN MIDI Clock + Start/Stop Out */
    uint8_t  step_page;     /* 0..3 (Steps 1-16 .. 49-64) */
    uint8_t  ctrl_all_on;   /* 1 when CTRL-ALL active */
    uint8_t  mute_mode;     /* 1 when B1 Mute Mode active */
    uint8_t  chromatic_on;  /* 1 when 6-Voice Poly Chromatic play active */
    uint8_t  held_step;     /* 0..63 or 0xFF if none held for P-Lock */
    uint8_t  shift_held;    /* 1 when dedicated SHIFT (GLO) button is held */
    uint8_t  edit_submode;  /* UiEditSubmode: TRIG / ACCENT / SLIDE / SWING */
    uint8_t  active_bank;   /* 0..3 for Flash Banks A..D */
    uint8_t  live_rec_on;   /* 1 when Live Record Overdub active */
    uint8_t  kit_dirty;     /* 1 when kit_live has unsaved edits */
    int8_t   poly_oct;      /* -2..+2 octave offset in POLY mode */
    uint8_t  song_cursor;   /* Selected row in UI_VIEW_SONG */
    uint16_t vu_peak_mask;  /* Snapshot from Core 1 telemetry */
    uint8_t  last_step;     /* Cached playhead for live dirty-strip updates */
    uint8_t  last_pat;
    uint8_t  last_playing;
    uint8_t  pad_mode;      /* 1=White keys play 16 drum pads live, 0=Step sequencer toggle */
    uint8_t  pat_mode;      /* 1=White keys select/chain Patterns A01..A16 */
    uint16_t last_vu;
    uint16_t dirty_strips;  /* 15-bit bitmask of dirty 16-line strips (15*16=240) */
    uint16_t dirty_dials;   /* 12-bit bitmask for ultra-fast single-dial sub-rect blits */
    uint8_t  scope_dirty;   /* 1 when live oscilloscope sub-rect should refresh */
    const volatile int8_t  *scope_buf; /* Optional pointer to DspEngine.scope_buf[64] */
    const volatile uint8_t *scope_wr;  /* Optional pointer to DspEngine.scope_wr */
    char     toast_msg[28]; /* Non-blocking confirmation toast in Strip 14 */
    uint16_t toast_ticks;   /* Countdown in ms */
    uint16_t splash_ticks;  /* Machinedrum boot intro splash countdown in ms */
    uint16_t strip_buf[MD16_TFT_WIDTH * MD16_TFT_STRIP_H]; /* 7,680 B DMA strip */
} UiState;

void ui_init(UiState *ui);
void ui_mark_all_dirty(UiState *ui);
void ui_toast(UiState *ui, const char *msg, uint16_t ms);
void ui_render_fast_subrects(UiState *ui, const Sequencer *seq);
uint8_t ui_render_dirty_strips_budget(UiState *ui, const Sequencer *seq, uint8_t max_strips);
uint8_t ui_render_dirty_strips(UiState *ui, const Sequencer *seq);

#ifdef __cplusplus
}
#endif

#endif /* MD16_UI_VIEWS_H */
