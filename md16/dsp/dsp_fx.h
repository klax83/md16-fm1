/**
 * @file dsp_fx.h
 * @brief Per-track FX (DIST/DECIM/AM/EQ/SVF/SEND) & Master Bus (ECHO, RBOX, DYNAMIX).
 */
#ifndef MD16_DSP_FX_H
#define MD16_DSP_FX_H

#include "dsp_types.h"
#include "../seq/seq_types.h"
#include "dsp_machines.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MD16_ECHO_FRAMES 4096U  /* 16,384 B stereo int16 @ 22.05 kHz = 186 ms */
#define MD16_RBOX_FRAMES 3072U  /*  6,144 B mono   int16 @ 22.05 kHz (fits 3,002-sample prime network) */

typedef struct {
    /* RHYTHM ECHO (48 KB) */
    int16_t  echo_buf[MD16_ECHO_FRAMES][2];
    uint32_t echo_wr;
    float    echo_decim_l, echo_decim_r;
    float    echo_lp_l, echo_lp_r;
    /* RBOX Gatebox Reverb (16 KB, prime combs [557, 641, 709, 809] + allpasses [113, 173]) */
    int16_t  rbox_buf[MD16_RBOX_FRAMES];
    uint32_t rbox_wr[6];
    float    rbox_lp[4];
    float    rbox_err[4]; /* First-order error-feedback noise shaping */
    float    rbox_decim;
    float    rbox_gate_env;
    float    rbox_gate_gain; /* Smoothed gate gain (zero clicks) */
    float    last_el, last_er, last_rl, last_rr; /* Per-instance half-rate hold */
    /* DYNAMIX Master EQ + Linked Stereo Compressor */
    float    lo_l, lo_r;
    float    hi_l, hi_r;
    float    comp_env;
    uint32_t dither_rng;
    uint8_t  half_phase;  /* Toggles 0/1 for 22.05 kHz half-rate master FX */
} MasterFXState;

void dsp_fx_init(MasterFXState *mfx);

void dsp_track_fx_sample(TrackDSP *v, float in,
                         float *mix_l, float *mix_r,
                         float *echo_l, float *echo_r,
                         float *rbox_in);

void dsp_master_process_block(MasterFXState *mfx, const MasterConfig *cfg,
                              MachineSharedMem *shared,
                              const float *mix_l, const float *mix_r,
                              const float *echo_l, const float *echo_r,
                              const float *rbox_in,
                              int16_t *out_interleaved_stereo);

#ifdef __cplusplus
}
#endif

#endif /* MD16_DSP_FX_H */
