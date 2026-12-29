/**
 * @file midi_router.c
 * @brief M_MIDI sequencer output (note, 3-note chord, 3x CC) & 24-PPQN clock receiver.
 */
#include "midi_router.h"
#include "../hal/fm1_hal.h"
#include <string.h>

static void flush_track_notes(MidiRouter *mr, uint8_t trk) {
    for (int n = 0; n < 3; ++n) {
        if (mr->active_notes[trk][n] != 0xFFU) {
            fm1_hal_midi_send((uint8_t)(0x80U | mr->active_ch[trk]), mr->active_notes[trk][n], 0U);
            mr->active_notes[trk][n] = 0xFFU;
        }
    }
}

void midi_router_init(MidiRouter *mr) {
    memset(mr, 0, sizeof(*mr));
    for (uint8_t t = 0; t < 16U; ++t) {
        mr->active_notes[t][0] = 0xFFU;
        mr->active_notes[t][1] = 0xFFU;
        mr->active_notes[t][2] = 0xFFU;
    }
}

void midi_router_send_track(MidiRouter *mr, uint8_t trk, const TrackConfig *tc,
                            const TriggerEvent *ev) {
    if (trk >= 16U || !tc || !ev) return;

    uint8_t ch = tc->aux[0] & 0x0FU;

    /* 1. Send up to 3 P-Lockable MIDI CCs (works on both normal & trigless locks) */
    if (tc->aux[7] & 1U) {
        for (int i = 0; i < 3; ++i) {
            uint8_t cc_num = tc->aux[4 + i];
            if (cc_num < 120U) {
                fm1_hal_midi_send((uint8_t)(0xB0U | ch), cc_num, ev->params[4 + i] & 0x7FU);
            }
        }
    }

    /* 2. Trigless P-Locks (EVT_SLIDE_ONLY) send CCs only without killing or firing notes */
    if (ev->type != EVT_NOTE_ON) return;

    /* 3. Flush any active chord notes before sending new Note-On(s) */
    flush_track_notes(mr, trk);

    int32_t note = (int32_t)tc->aux[1] + ((int32_t)ev->params[0] - 64);
    if (note < 0) note = 0;
    if (note > 127) note = 127;

    uint8_t vel = ev->velocity & 0x7FU;
    if (vel == 0U) vel = 1U;
    fm1_hal_midi_send((uint8_t)(0x90U | ch), (uint8_t)note, vel);
    mr->active_notes[trk][0] = (uint8_t)note;

    if (tc->aux[2] > 0U && (note + tc->aux[2]) <= 127) {
        uint8_t c1 = (uint8_t)(note + tc->aux[2]);
        fm1_hal_midi_send((uint8_t)(0x90U | ch), c1, vel);
        mr->active_notes[trk][1] = c1;
    }
    if (tc->aux[3] > 0U && (note + tc->aux[3]) <= 127) {
        uint8_t c2 = (uint8_t)(note + tc->aux[3]);
        fm1_hal_midi_send((uint8_t)(0x90U | ch), c2, vel);
        mr->active_notes[trk][2] = c2;
    }

    mr->active_ch[trk]      = ch;
    mr->gate_ticks_rem[trk] = (uint16_t)(1U + (ev->params[1] >> 4)); /* 1..8 steps */
}

void midi_router_tick_gates(MidiRouter *mr) {
    for (uint8_t t = 0; t < 16U; ++t) {
        if (mr->active_notes[t][0] != 0xFFU) {
            if (mr->gate_ticks_rem[t] > 0U) {
                mr->gate_ticks_rem[t]--;
            }
            if (mr->gate_ticks_rem[t] == 0U) {
                flush_track_notes(mr, t);
            }
        }
    }
}

void midi_router_all_notes_off(MidiRouter *mr) {
    for (uint8_t t = 0; t < 16U; ++t) {
        flush_track_notes(mr, t);
        mr->gate_ticks_rem[t] = 0U;
    }
}

bool midi_router_rx_realtime(MidiRouter *mr, uint8_t byte) {
    if (byte == 0xFAU) { /* MIDI Start */
        mr->ext_running  = 1U;
        mr->ext_ppqn_cnt = 0U;
        return false;
    }
    if (byte == 0xFBU) { /* MIDI Continue */
        mr->ext_running = 1U;
        return false;
    }
    if (byte == 0xFCU) { /* MIDI Stop */
        mr->ext_running = 0U;
        midi_router_all_notes_off(mr);
        return false;
    }
    if (byte == 0xF8U && mr->ext_clock_mode && mr->ext_running) {
        mr->ext_ppqn_cnt++;
        if (mr->ext_ppqn_cnt >= 6U) { /* 6 MIDI clocks = 1 sixteenth note */
            mr->ext_ppqn_cnt = 0U;
            return true; /* Advance sequencer 1 step */
        }
    }
    return false;
}
