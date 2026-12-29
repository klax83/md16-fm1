/**
 * @file dsp_machines.h
 * @brief Sound engine trigger & per-sample render API for all MD-16 Machines.
 */
#ifndef MD16_DSP_MACHINES_H
#define MD16_DSP_MACHINES_H

#include "dsp_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MD16_KS_POOL_COUNT 4U
#define MD16_KS_LINE_LEN   768U
#define MD16_UW_BUF_LEN    12288U /* 557 ms mono @ 22.05 kHz 8-bit u-law */

typedef struct {
    float            ks_buf[MD16_KS_POOL_COUNT][MD16_KS_LINE_LEN]; /* 12,288 B */
    uint8_t          ks_owner[MD16_KS_POOL_COUNT];                 /* 0..15 or 0xFF */
    TrackDSP        *ks_voice[MD16_KS_POOL_COUNT];                 /* Active owner ptr for clean steal */
    uint8_t          uw_buf[MD16_UW_BUF_LEN];                      /* 32,768 B */
    UwRecState       uw_rec;                                       /* 24 B */
    volatile uint8_t xip_mute;                                     /* 1 during Flash erase */
    volatile uint8_t xip_muted_ack;                                /* Core 1 ack after entering XIP-safe mute */
} MachineSharedMem;

void  dsp_machines_init(MachineSharedMem *mem);
void  dsp_machine_trigger(TrackDSP *v, uint8_t track_idx, MachineSharedMem *mem);
float dsp_machine_sample(TrackDSP *v, MachineSharedMem *mem);

#ifdef __cplusplus
}
#endif

#endif /* MD16_DSP_MACHINES_H */
