/**
 * @file dsp_engine.h
 * @brief Core 1 lock-free real-time 16-track DSP engine API.
 */
#ifndef MD16_DSP_ENGINE_H
#define MD16_DSP_ENGINE_H

#include "dsp_types.h"
#include "dsp_machines.h"
#include "dsp_fx.h"
#include "../seq/seq_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MD16_POLY_VOICES 10U

typedef struct {
    TrackDSP         voices[MD16_NUM_TRACKS];     /* 3,456 B (16 sequencer tracks) */
    TrackDSP         poly_voices[MD16_POLY_VOICES];/* 2,160 B (10-voice polyphonic chord/pad pool) */
    LfoState         lfos[MD16_NUM_TRACKS];       /*   384 B */
    MachineSharedMem shared;                      /* ~24 KB  */
    MasterFXState    mfx;                         /* ~23 KB  */
    MasterConfig     master_live;                 /* Core 1 live master FX params (CMD_SET_MASTER) */
    const Kit       *active_kit;
    KitManager      *kit_mgr;                     /* For core1_shadow_ack handshake */
    TriggerSPSC     *trig_q;
    ParamSPSC       *param_q;
    float             bpm;
    volatile uint16_t vu_peak_mask;               /* Core 1 -> Core 0 telemetry */
    uint8_t           active_voice_count;
    uint8_t           poly_rr;
    volatile int8_t   scope_buf[64];              /* Live master oscilloscope trace */
    volatile uint8_t  scope_wr;
} DspEngine;

void dsp_engine_init(DspEngine *eng, KitManager *km, TriggerSPSC *tq, ParamSPSC *pq);
bool dsp_spsc_push_trig(TriggerSPSC *q, const TriggerEvent *ev);
bool dsp_spsc_push_cmd(ParamSPSC *q, const ParamCmd *cmd);
void dsp_engine_process_block(DspEngine *eng, int16_t *out_interleaved_stereo);

#ifdef __cplusplus
}
#endif

#endif /* MD16_DSP_ENGINE_H */
