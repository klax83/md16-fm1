/**
 * @file sequencer.h
 * @brief 16-track 64-step Machinedrum sequencer, Pattern Chaining, Song Mode & CTR/MIDI machines.
 */
#ifndef MD16_SEQUENCER_H
#define MD16_SEQUENCER_H

#include <stdint.h>
#include <stdbool.h>
#include "seq_types.h"
#include "plock.h"
#include "kit.h"
#include "midi_router.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MD16_MAX_CHAIN_LINKS 64U
#define MD16_MAX_SONG_ROWS   64U

typedef enum {
    CHAIN_LOOP     = 0,
    CHAIN_ONE_SHOT = 1,
    CHAIN_BREAKOUT = 2
} ChainMode;

typedef struct {
    uint8_t pat_id;
    uint8_t repeats;
} ChainLink;

typedef struct {
    Pattern     patterns[16];             /* 6,656 B hot patterns */
    SongRow     song_rows[MD16_MAX_SONG_ROWS]; /* 768 B persistent song rows */
    ChainLink   chain[MD16_MAX_CHAIN_LINKS];   /* 128 B live pattern chain */
    uint8_t     chain_len;
    uint8_t     chain_pos;
    uint8_t     chain_rep_cur;
    uint8_t     chain_mode;               /* ChainMode */
    uint8_t     song_mode_active;         /* 0=Pattern/Chain, 1=Song Mode */
    uint8_t     song_row_count;
    uint8_t     song_row_idx;
    uint8_t     song_rep_cur;
    uint8_t     playing;
    uint8_t     fill_held;                /* 1 when FILL button held for PL_COND */
    uint8_t     cur_pat;                  /* 0..15 */
    uint8_t     queued_pat;               /* 0..15 or 0xFF=none */
    uint8_t     master_step;              /* 0..63 */
    uint8_t     trk_step[16];             /* Per-track polymetric step counter */
    uint16_t    mute_mask;                /* bit t = 1 => track t muted */
    uint16_t    global_bpm_x10;           /* e.g. 1320 = 132.0 BPM */
    uint32_t    cycle_count;              /* Pattern repeat counter for 1:2 / 2:2 conds */
    uint32_t    rng_state;
    float       sample_accum;             /* Exact fractional sample clock accumulator */
    Kit        *bank_kits;                /* Optional 16-kit bank array for Pattern.kit_id auto-load */
    KitManager *km;
    PLockStore *pl;
    TriggerSPSC *tq;
    ParamSPSC   *pq;
    MidiRouter  *midi;
} Sequencer;

void sequencer_init(Sequencer *seq, KitManager *km, PLockStore *pl,
                    TriggerSPSC *tq, ParamSPSC *pq, MidiRouter *midi);
void sequencer_pattern_init(Pattern *p, uint8_t len);
void sequencer_start(Sequencer *seq);
void sequencer_stop(Sequencer *seq);

/* Live Pattern Chaining */
void sequencer_chain_clear(Sequencer *seq);
bool sequencer_chain_push(Sequencer *seq, uint8_t pat_id, uint8_t repeats);
void sequencer_queue_pattern(Sequencer *seq, uint8_t pat_id);
void sequencer_select_pattern_now(Sequencer *seq, uint8_t pat_id);

/* Persistent Song Mode */
void sequencer_song_clear(Sequencer *seq);
bool sequencer_song_add_row(Sequencer *seq, const SongRow *row);
void sequencer_song_enable(Sequencer *seq, bool enable);

/* Step Utilities */
void sequencer_rotate_track(Sequencer *seq, uint8_t pat, uint8_t trk, int8_t dir);
void sequencer_advance_step(Sequencer *seq);
void sequencer_advance_samples(Sequencer *seq, uint32_t num_samples);

#ifdef __cplusplus
}
#endif

#endif /* MD16_SEQUENCER_H */
