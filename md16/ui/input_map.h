/**
 * @file input_map.h
 * @brief M-VAVE FM-1 27-key silicone keyboard, 4-knob, data wheel & function button mapper.
 */
#ifndef MD16_INPUT_MAP_H
#define MD16_INPUT_MAP_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_views.h"
#include "../seq/sequencer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BTN_PLAY  = 0,
    BTN_REC   = 1,
    BTN_SHIFT = 2,
    BTN_EDIT  = 3,
    BTN_PAT   = 4,
    BTN_OCT_M = 5,
    BTN_OCT_P = 6,
    BTN_WHEEL = 7
} PanelButton;

typedef struct {
    uint8_t     shift_held;
    uint8_t     rec_held;
    uint8_t     pat_held;
    uint8_t     b2_held;      /* B2: Solo / Ctrl-All Exclude modifier */
    uint8_t     b9_held;      /* B9: Clear modifier */
    uint8_t     b10_held;     /* B10: Ctrl-All modifier */
    uint8_t     plock_written;/* Tracks if a knob moved while holding a step key */
    uint16_t    held_white_mask;   /* Bitmask of all currently held white keys (poly swipe!) */
    uint16_t    plock_written_mask;/* Bitmask of held white keys that received a P-Lock */
    uint8_t     held_step_num[16]; /* Absolute step 0..63 captured at key-down per white key */
    uint8_t     clipboard_step_valid;
    uint8_t     clipboard_params[8];
    TrackConfig clipboard_track;
    uint8_t     clipboard_track_valid;
    uint8_t     clipboard_pat_src; /* 0..15 or 0xFF if none */
    uint8_t     clipboard_kit_valid;
    Kit         clipboard_kit;
} InputState;

void input_init(InputState *in);
void input_on_white_key(InputState *in, UiState *ui, Sequencer *seq, uint8_t w_idx, bool down);
void input_on_black_key(InputState *in, UiState *ui, Sequencer *seq, uint8_t b_idx, bool down);
void input_on_knob(InputState *in, UiState *ui, Sequencer *seq, uint8_t knob_idx, int8_t delta);
void input_on_button(InputState *in, UiState *ui, Sequencer *seq, PanelButton btn, bool down);

#ifdef __cplusplus
}
#endif

#endif /* MD16_INPUT_MAP_H */
