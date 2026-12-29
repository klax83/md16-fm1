/**
 * @file midi_router.h
 * @brief USB/BLE/TRS MIDI output router, M_MIDI track emitter & 24-PPQN clock sync.
 */
#ifndef MD16_MIDI_ROUTER_H
#define MD16_MIDI_ROUTER_H

#include <stdint.h>
#include <stdbool.h>
#include "../seq/seq_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t  active_notes[16][3]; /* Root + 2 chord notes per track (0xFF = none) */
    uint8_t  active_ch[16];       /* MIDI channel 0..15 */
    uint16_t gate_ticks_rem[16];  /* Remaining sequencer ticks before Note-Off */
    uint8_t  ext_clock_mode;      /* 0=internal, 1=external 24 PPQN */
    uint8_t  ext_running;
    uint8_t  ext_ppqn_cnt;
    uint8_t  pad;
} MidiRouter;

void midi_router_init(MidiRouter *mr);
void midi_router_send_track(MidiRouter *mr, uint8_t trk, const TrackConfig *tc,
                            const TriggerEvent *ev);
void midi_router_tick_gates(MidiRouter *mr);
void midi_router_all_notes_off(MidiRouter *mr);
bool midi_router_rx_realtime(MidiRouter *mr, uint8_t byte);

#ifdef __cplusplus
}
#endif

#endif /* MD16_MIDI_ROUTER_H */
