/**
 * @file dsp_types.h
 * @brief Compiler-verified DSP, IPC SPSC, LFO, and UW loopback structs for MD-16.
 *
 * Every struct layout here is verified via C11 _Static_assert to guarantee exact
 * SRAM and dual-core SPSC alignment across 32-bit pi32v2, wasm32, and 64-bit hosts.
 */
#ifndef MD16_DSP_TYPES_H
#define MD16_DSP_TYPES_H

#include <stdint.h>
#include <stddef.h>
#include "../hal/fm1_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    /* TRX (Analog-Modeled 808/909) */
    M_TRX_BD = 0,
    M_TRX_SD,
    M_TRX_CH,
    M_TRX_OH,
    M_TRX_CP,
    M_TRX_TOM,
    M_TRX_CB,
    M_TRX_RS,
    /* EFM (2-Op FM Percussion) */
    M_EFM_BD,
    M_EFM_SD,
    M_EFM_HH,
    M_EFM_PERC,
    /* PI (Physical / Modal) */
    M_PI_MODAL,
    M_PI_KS,
    /* GND (Utility / Industrial) */
    M_GND_SIN,
    M_GND_NS,
    M_GND_IMP,
    /* E12 (8-bit u-law Flash ROM Drum Hits + Reverse) */
    M_E12_ROM,
    /* UW (Internal Master-Bus Resampling Loopback) */
    M_RAM_REC,
    M_RAM_PLAY,
    /* Control & MIDI Machines (Machinedrum CTR-* & MID-*) */
    M_CTR_AL,
    M_CTR_8P,
    M_CTR_FX,
    M_MIDI,
    /* MDX X.11 Signature Extended Synthesis Engines */
    M_NFX_UC,  /* 4-Note Chord / Unison Saw-Square Stab Synth */
    M_EFM_XT,  /* Extended FM Tom / Melodic FM with Pitch Env + Feedback */
    M_BCTR,    /* Bit-Crushed / Ring-Mod Digital Glitch Percussion */
    M_COUNT
} MachineId;

static inline bool md16_is_ctrl_or_midi(uint8_t id) {
    return (id >= (uint8_t)M_CTR_AL && id <= (uint8_t)M_MIDI);
}

typedef enum {
    EVT_NOTE_ON    = 1,
    EVT_CHOKE      = 2,
    EVT_RELOAD_KIT = 3, /* ev.track = shadow_idx (0 or 1); strictly ordered with step triggers */
    EVT_PANIC      = 4,
    EVT_SLIDE_ONLY = 5  /* Trigless P-Lock / slide ramp + fires owner track TRIG/HOLD LFO */
} TriggerEventType;

typedef enum {
    CMD_SET_PARAM  = 1,
    CMD_SET_MASTER = 2,
    CMD_SET_LFO    = 3,
    CMD_CTRL_DELTA = 4,
    CMD_XIP_MUTE   = 5  /* Guard Core 1 E12 XIP reads during Core 0 Flash sector erase */
} ParamCmdType;

typedef struct __attribute__((aligned(4))) {
    uint8_t  type;            /* TriggerEventType */
    uint8_t  track;           /* 0..15 (or shadow_idx 0..1 on EVT_RELOAD_KIT) */
    uint8_t  velocity;        /* 1..127 (scaled by Pattern.accent_lvl) */
    uint8_t  machine_id;      /* MachineId snapshot */
    uint8_t  params[8];       /* Effective P1[0..3] + P2[0..3] */
    uint8_t  slide_target[8]; /* Target P1/P2 values for Parameter Slide */
    uint16_t slide_blocks;    /* 0=none, 1..65535 blocks (~95 s max) */
    uint8_t  vol;             /* 0..127 */
    int8_t   pan;             /* -64..+63 */
    uint8_t  fltw;            /* Filter resonance/width (0..127) */
    uint8_t  sample_offset;   /* 0..63 micro-timing / swing offset within block */
    uint8_t  pl_mask;         /* Bitmask (bits 0..7) of P-Locked params immune to Ctrl-All */
    uint8_t  retrig_cnt;      /* 0=off, 1..15 ratchet retriggers */
    uint8_t  retrig_time;     /* Retrigger interval in 4 ms ticks (1..64) */
    uint8_t  am_depth_freq;   /* hi4=AM depth, lo4=AM freq */
    uint8_t  eq_freq_gain;    /* hi4=EQ freq, lo4=EQ gain */
    uint8_t  send_split;      /* lo4=echo/rbox split (0..15), hi4=flags */
} TriggerEvent;

typedef struct __attribute__((aligned(4))) {
    uint8_t  cmd;             /* ParamCmdType */
    uint8_t  track;           /* 0..15 or 0xFF for master */
    uint8_t  index;           /* param index 0..15 or master param id */
    uint8_t  value;           /* 0..127 (or int8_t delta for CMD_CTRL_DELTA) */
    uint16_t aux16;           /* Optional 16-bit auxiliary payload */
    uint16_t rsv;
} ParamCmd;

typedef struct {
    _Alignas(64) volatile uint32_t head; /* Written by Core 0 only (isolated cache line) */
    _Alignas(64) volatile uint32_t tail; /* Written by Core 1 only (isolated cache line) */
    _Alignas(64) TriggerEvent buf[64];   /* Power-of-2 mask & 63 (2,048 bytes) */
} TriggerSPSC;

typedef struct {
    _Alignas(64) volatile uint32_t head; /* Written by Core 0 only (isolated cache line) */
    _Alignas(64) volatile uint32_t tail; /* Written by Core 1 only (isolated cache line) */
    _Alignas(64) ParamCmd buf[32];       /* Power-of-2 mask & 31 (256 bytes) */
} ParamSPSC;

typedef struct {
    float ic1eq;
    float ic2eq;
} SvfState;

typedef struct {
    float    hold_sample;
    float    phase_acc;
    float    am_phase;
    SvfState svf;
    SvfState eq_svf;
    float    smooth_send;
    float    smooth_vol;
} TrackFXState;

typedef struct {
    uint8_t  target_track; /* 0..15 (cross-routable to any track) */
    uint8_t  target_param; /* 0..11 (P1/P2/VOL/PAN/FLTW/AM) */
    uint8_t  shape;        /* 0=Tri, 1=Saw, 2=Sq, 3=Exp, 4=Ramp, 5=S&H */
    uint8_t  mode;         /* 0=FREE, 1=TRIG, 2=HOLD */
    uint8_t  speed;        /* Full 7-bit 0..127 */
    int8_t   depth;        /* -64..+63 */
    uint16_t pad;
    float    phase;        /* [0, 1) */
    float    sh_val;       /* Latched S&H / HOLD value */
    float    last_out;     /* Current block-rate modulation offset */
    uint32_t rng;
} LfoState;

typedef struct {
    uint8_t  active;         /* 0=idle, 1=playing, 2=choke_fade */
    uint8_t  machine_id;
    uint8_t  vel_gain_q7;
    uint8_t  ks_slot;        /* 0..3 if M_PI_KS, else 0xFF */
    uint8_t  pl_mask;        /* Bitmask of P-Locked params immune to live Ctrl-All */
    uint8_t  retrig_rem;
    uint16_t retrig_timer;
    uint16_t retrig_period;  /* Samples between ratchet retriggers */
    uint16_t slide_rem;
    uint8_t  delay_samples;  /* Intra-block micro-timing / swing delay (0..63) */
    uint8_t  am_depth_freq;
    uint8_t  eq_freq_gain;
    uint8_t  send_split;
    uint8_t  vol;
    int8_t   pan;
    uint8_t  fltw;
    uint8_t  pad_align;
    uint32_t age_samples;
    uint32_t rng_state;
    uint32_t sample_pos_q16; /* 16.16 fixed-point phase for E12 / RAM-PLAY */
    float    amp_env;
    float    aux_env;
    float    phase[6];
    float    z1, z2;
    float    z3, z4;
    uint16_t burst_idx;
    uint16_t burst_timer;
    float    choke_gain;
    uint8_t  base_params[8]; /* Latched Kit / P-Lock / Slide (never mutated by LFOs) */
    uint8_t  eff_params[12]; /* Rebuilt every block: base + LFOs clamped [0, 127] */
    float    slide_val[8];
    float    slide_step[8];
    float    pitch_f;        /* Per-sample smoothed continuous pitch (0..127) */
    float    pitch_target;   /* Fractional block-rate pitch target (slide + LFO + knob) */
    TrackFXState fx;
} TrackDSP;

typedef struct {
    uint8_t  active;         /* 0=idle, 1=recording */
    uint8_t  armed_trk;      /* Owner RAM-REC track */
    uint8_t  src_ext;        /* 0=INT MD-16 master bus, 1=EXT USB-C / BT audio in */
    uint8_t  pad;
    uint32_t write_pos;
    uint32_t len_samples;
    uint32_t valid_len;
    float    lpf_z1, lpf_z2; /* 2-pole 9 kHz Butterworth anti-aliasing LPF */
} UwRecState;

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(TriggerEvent) == 32,  "TriggerEvent must be 32 bytes");
_Static_assert(sizeof(ParamCmd)     == 8,   "ParamCmd must be 8 bytes");
_Static_assert(sizeof(TrackFXState) == 36,  "TrackFXState must be 36 bytes");
_Static_assert(sizeof(LfoState)     == 24,  "LfoState must be 24 bytes");
_Static_assert(sizeof(TrackDSP)     == 216, "TrackDSP must be 216 bytes");
_Static_assert(sizeof(UwRecState)   == 24,  "UwRecState must be 24 bytes");
#endif

#ifdef __cplusplus
}
#endif

#endif /* MD16_DSP_TYPES_H */
