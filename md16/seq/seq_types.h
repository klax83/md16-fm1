/**
 * @file seq_types.h
 * @brief Compiler-verified Kit, Pattern, Song Mode, and Intrusive Linked P-Lock structs.
 */
#ifndef MD16_SEQ_TYPES_H
#define MD16_SEQ_TYPES_H

#include <stdint.h>
#include <stddef.h>
#include "../dsp/dsp_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PLOCK_POOL_SIZE    4096U
#define PLOCK_BUCKET_COUNT 1024U
#define PLOCK_NIL          0xFFFFU

typedef enum {
    PL_P1_0 = 0, PL_P1_1 = 1, PL_P1_2 = 2, PL_P1_3 = 3,
    PL_P2_0 = 4, PL_P2_1 = 5, PL_P2_2 = 6, PL_P2_3 = 7,
    PL_VOL  = 8,
    PL_PAN  = 9,
    PL_FLTW = 10,
    PL_RTRG = 11, /* (cnt:4 << 4) | (time_idx:4) */
    PL_LFO_S = 12,
    PL_LFO_D = 13,
    PL_AM_D  = 14,
    PL_AM_F  = 15,
    PL_EQF   = 16,
    PL_EQG   = 17,
    PL_MICRO_TIME = 18,
    PL_COND  = 19,
    PL_PARAM_COUNT = 20
} PLockParamId;

typedef struct __attribute__((aligned(8))) {
    uint64_t trig[16];     /* 128 B: 16 tracks x 64 steps trigger mask */
    uint64_t accent[16];   /* 128 B: per-track per-step accent mask */
    uint64_t slide[16];    /* 128 B: per-track per-step parameter slide mask */
    uint64_t swing_mask;   /*   8 B: global per-step swing mask */
    uint8_t  trk_len[16];  /*  16 B: per-track step length (1..64) */
    uint8_t  master_len;   /*   1 B: pattern reset length (1..64) */
    uint8_t  swing_amt;    /*   1 B: 50..80 (%) */
    uint8_t  accent_lvl;   /*   1 B: accent boost (0..127) */
    uint8_t  scale_div;    /*   1 B: 0=1x, 1=2x, 2=1/2x, 3=3/4x */
    uint8_t  kit_id;       /*   1 B: linked Kit 0..15 */
    uint8_t  rsv1;
    uint16_t bpm_x10;      /*   2 B: optional pattern BPM (0 = follow global) */
} Pattern;

typedef struct __attribute__((aligned(4))) {
    uint8_t  pat_id;       /* 0..15 (or 0xFE=LOOP_TO, 0xFF=HALT) */
    uint8_t  repeats;      /* 1..64 */
    uint8_t  start_step;   /* 0..63 offset */
    uint8_t  length;       /* 1..64 steps */
    uint16_t mute_mask;    /* 16-track mute snapshot */
    uint16_t bpm_x10;      /* 0 = keep current BPM */
    uint8_t  loop_target;  /* Target row index if pat_id == 0xFE */
    uint8_t  flags;
    uint16_t pad;
} SongRow;

typedef struct __attribute__((packed)) {
    uint16_t key;          /* [pat:4 | trk:4 | step:6] */
    uint8_t  param_id;     /* PLockParamId (0..19) */
    uint8_t  value;        /* 0..127 */
    uint16_t next;         /* Next node in bucket or free-list, or PLOCK_NIL */
} PLockNode;

typedef struct __attribute__((aligned(8))) {
    uint64_t  step_bitmap[16][16];
    uint16_t  bucket_head[PLOCK_BUCKET_COUNT];
    PLockNode pool[PLOCK_POOL_SIZE];
    uint16_t  free_head;
    uint16_t  used_count;
    uint32_t  reserved;
} PLockStore;

typedef struct __attribute__((aligned(4))) {
    uint8_t machine_id;
    uint8_t params[8];      /* P1[0..3], P2[0..3] */
    uint8_t vol;
    int8_t  pan;
    uint8_t fltw;
    uint8_t am_depth_freq;  /* hi4=AM depth, lo4=AM freq */
    uint8_t eq_freq_gain;   /* hi4=EQ freq, lo4=EQ gain */
    uint8_t lfo_dest;       /* hi4=target_track, lo4=target_param */
    uint8_t lfo_speed;      /* Full 7-bit 0..127 */
    int8_t  lfo_depth;      /* -64..+63 */
    uint8_t lfo_shape_mode; /* hi4=shape (0..5), lo2=FREE/TRIG/HOLD */
    uint8_t send_split;     /* lo4=echo/rbox balance (0..15) */
    uint8_t flags;          /* bit0:mute, bits1..3:choke_grp */
    uint8_t aux[8];         /* CTR-8P targets OR M_MIDI ch/note/chord/3xCC */
} TrackConfig;

typedef struct __attribute__((aligned(4))) {
    uint8_t echo_time, echo_fb, echo_filt, echo_lvl;
    uint8_t rbox_pred, rbox_dec, rbox_damp, rbox_gate;
    uint8_t rbox_lev, dyn_thresh, dyn_ratio, dyn_lo;
    uint8_t dyn_hi, dyn_makeup, uw_cfg, rsv;
} MasterConfig;

typedef struct __attribute__((aligned(4))) {
    char         name[12];
    TrackConfig  tracks[16];     /* 448 bytes */
    MasterConfig master;         /*  16 bytes */
    uint16_t     ctrl_all_mask;  /* bit t = 1 => Track t EXCLUDED from Ctrl-All */
    uint16_t     pad;
    uint16_t     trig_link[16];  /* 32 B: bitmask of slave tracks triggered by Track t */
} Kit;

typedef struct {
    Kit              kit_saved;           /* Clean snapshot anchor */
    Kit              kit_live;            /* Active per-track edits */
    Kit              kit_audio_shadow[2]; /* Double-buffered Core 1 shadow */
    _Alignas(64) volatile uint8_t core1_shadow_ack; /* Isolated D-cache line (Core 1 writes) */
    _Alignas(64) uint8_t          active_shadow_idx;/* Isolated D-cache line (Core 0 writes) */
    uint8_t          active_kit_id;       /* Currently loaded bank kit index (0..15) */
    uint8_t          reload_pending;      /* 0=none, 1=quantized bar-end reload */
    uint8_t          pad;
    int8_t           ctrl_all_delta[8];   /* Relative global offset (-127..+127) */
} KitManager;

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(Pattern)      == 416,   "Pattern must be 416 bytes");
_Static_assert(sizeof(SongRow)      == 12,    "SongRow must be 12 bytes");
_Static_assert(sizeof(PLockNode)    == 6,     "PLockNode must be 6 bytes");
_Static_assert(sizeof(PLockStore)   == 28680, "PLockStore must be 28,680 bytes");
_Static_assert(sizeof(TrackConfig)  == 28,    "TrackConfig must be 28 bytes");
_Static_assert(sizeof(MasterConfig) == 16,    "MasterConfig must be 16 bytes");
_Static_assert(sizeof(Kit)          == 512,   "Kit must be 512 bytes");
#endif

#ifdef __cplusplus
}
#endif

#endif /* MD16_SEQ_TYPES_H */
