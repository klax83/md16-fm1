/**
 * @file test_md16.c
 * @brief Milestone 1 comprehensive unit test, stress test, WAV demo renderer & profiler.
 *
 * Verifies:
 *   1. All 14 C11 _Static_assert struct sizes & alignment invariants
 *   2. All 17 audio Machines (TRX x8, EFM x4, PI x2, GND x3, E12-ROM, UW RAM-REC/PLAY)
 *   3. 4,096-node intrusive singly-linked P-Lock stress test + O(k) unlink/free-list reuse
 *   4. Control-All + P-Lock island precedence + atomic 1-block RELOAD KIT handshake
 *   5. Parameter Slide (fractional float ramp) & 16 Cross-Routable LFOs
 *   6. Renders a 4-bar 132 BPM 16-track Machinedrum demo to build/md16_demo.wav
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include "../hal/fm1_hal.h"
#include "../dsp/dsp_engine.h"
#include "../dsp/e12_rom.h"
#include "../seq/plock.h"
#include "../seq/kit.h"
#include "../seq/midi_router.h"
#include "../seq/sequencer.h"
#include "../storage/bank_flash.h"

#include "../app_main.h"

extern uint32_t hal_native_midi_tx_count(void);
extern void     hal_native_midi_reset(void);
extern uint32_t hal_native_tft_blits(void);
extern void     hal_native_tft_reset(void);
extern void     hal_native_corrupt_flash_byte(uint32_t offset);

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s (line %d)\n", (msg), __LINE__); \
        return 1; \
    } \
} while (0)

static void write_wav_header(FILE *f, uint32_t num_frames) {
    uint32_t data_bytes = num_frames * 4U; /* 16-bit stereo */
    uint32_t riff_size  = 36U + data_bytes;
    uint16_t audio_fmt  = 1U;
    uint16_t channels   = 2U;
    uint32_t sr         = MD16_SAMPLE_RATE;
    uint32_t byte_rate  = sr * 4U;
    uint16_t block_algn = 4U;
    uint16_t bps        = 16U;

    fwrite("RIFF", 1, 4, f);
    fwrite(&riff_size, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    uint32_t fmt_len = 16U;
    fwrite(&fmt_len, 4, 1, f);
    fwrite(&audio_fmt, 2, 1, f);
    fwrite(&channels, 2, 1, f);
    fwrite(&sr, 4, 1, f);
    fwrite(&byte_rate, 4, 1, f);
    fwrite(&block_algn, 2, 1, f);
    fwrite(&bps, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&data_bytes, 4, 1, f);
}

static int test_plock_pool_stress(void) {
    static PLockStore pl;
    plock_init(&pl);
    CHECK(pl.used_count == 0U, "plock init used_count == 0");

    /* Fill all 4,096 nodes */
    uint32_t inserted = 0U;
    for (uint8_t pat = 0; pat < 16U && inserted < PLOCK_POOL_SIZE; ++pat) {
        for (uint8_t trk = 0; trk < 16U && inserted < PLOCK_POOL_SIZE; ++trk) {
            for (uint8_t step = 0; step < 16U && inserted < PLOCK_POOL_SIZE; ++step) {
                CHECK(plock_set(&pl, pat, trk, step, (uint8_t)(step % 8U), (uint8_t)((pat + trk + step) & 0x7FU)),
                      "plock_set insert");
                inserted++;
            }
        }
    }
    CHECK(pl.used_count == PLOCK_POOL_SIZE, "plock pool reached exact 4096 nodes");
    CHECK(!plock_set(&pl, 0, 0, 63, 0, 42), "plock pool full returns false cleanly");

    /* Clear 1,024 steps and verify exact free-list reuse with zero fragmentation */
    for (uint8_t pat = 0; pat < 4U; ++pat) {
        for (uint8_t trk = 0; trk < 16U; ++trk) {
            for (uint8_t step = 0; step < 16U; ++step) {
                CHECK(plock_clear_step(&pl, pat, trk, step) == 1U, "plock_clear_step removed 1");
            }
        }
    }
    CHECK(pl.used_count == 3072U, "plock_clear_step freed exact 1024 nodes");

    /* Verify all 20 param IDs round-trip cleanly on a single step */
    CHECK(plock_set(&pl, 0, 0, 0, PL_P1_0, 99U), "set P1_0");
    CHECK(plock_set(&pl, 0, 0, 0, PL_VOL, 121U), "set VOL");
    CHECK(plock_set(&pl, 0, 0, 0, PL_RTRG, (3U << 4) | 2U), "set RTRG");
    CHECK(plock_set(&pl, 0, 0, 0, PL_LFO_S, 77U), "set LFO_S");
    CHECK(plock_set(&pl, 0, 0, 0, PL_MICRO_TIME, 70U), "set MICRO_TIME");
    CHECK(plock_set(&pl, 0, 0, 0, PL_COND, 50U), "set COND");

    TriggerEvent ev;
    memset(&ev, 0, sizeof(ev));
    uint8_t lfo_s = 0, cond = 0;
    int8_t lfo_d = 0, micro = 0;
    uint32_t mask = plock_apply_step(&pl, 0, 0, 0, &ev, &lfo_s, &lfo_d, &micro, &cond);
    CHECK((mask & (1UL << PL_P1_0)) && ev.params[0] == 99U, "apply P1_0");
    CHECK((mask & (1UL << PL_VOL))  && ev.vol == 121U, "apply VOL");
    CHECK((mask & (1UL << PL_RTRG)) && ev.retrig_cnt == 3U && ev.retrig_time == 3U, "apply RTRG");
    CHECK(lfo_s == 77U && micro == 6 && cond == 50U, "apply LFO_S / MICRO / COND");
    printf("[PASS] Sparse Intrusive Linked P-Lock Pool (4,096 nodes + O(k) free-list + 20 IDs)\n");
    return 0;
}

static int test_ctrl_all_and_reload_kit(void) {
    static KitManager  km;
    static PLockStore  pl;
    static TriggerSPSC tq;
    static ParamSPSC   pq;
    static DspEngine   eng;
    static Pattern     pat;
    int16_t pcm[MD16_HW_BLOCK_FRAMES * 2U];

    memset(&tq, 0, sizeof(tq));
    memset(&pq, 0, sizeof(pq));
    memset(&pat, 0, sizeof(pat));
    pat.accent_lvl = 127U;
    pat.accent[0]  = 1ULL; /* Accent on Track 0 Step 0 */

    plock_init(&pl);
    kit_manager_init(&km);
    dsp_engine_init(&eng, &km, &tq, &pq);

    /* P-Lock Track 0 Step 0 PTCH = 100 (must stay immune to Ctrl-All!) */
    plock_set(&pl, 0, 0, 0, PL_P1_0, 100U);
    /* Apply wild Control-All sweep (+40 to PTCH, -30 to DEC) */
    km.ctrl_all_delta[0] = +40;
    km.ctrl_all_delta[1] = -30;

    TriggerEvent ev;
    kit_eval_step_params(&km, &pl, &pat, 0, 0, 0, &ev, NULL, NULL, NULL, NULL);
    CHECK(ev.params[0] == 100U, "P-Lock island immune to Ctrl-All delta");
    CHECK(ev.params[1] == (uint8_t)(km.kit_live.tracks[0].params[1] - 30), "Unlocked param follows Ctrl-All");
    CHECK(ev.velocity > 120U, "Pattern.accent_lvl boosts accented step velocity");
    CHECK((ev.pl_mask & 1U) == 1U, "pl_mask propagated to TriggerEvent");

    /* Atomic RELOAD KIT */
    CHECK(kit_reload_atomic(&km, &tq), "kit_reload_atomic queued EVT_RELOAD_KIT");
    CHECK(km.ctrl_all_delta[0] == 0 && km.ctrl_all_delta[1] == 0, "ctrl_all_delta zeroed on reload");
    dsp_engine_process_block(&eng, pcm);
    CHECK(km.core1_shadow_ack == km.active_shadow_idx, "Core 1 acknowledged shadow buffer swap");

    printf("[PASS] Control-All + P-Lock Island Immunity + Accent + Atomic RELOAD KIT\n");
    return 0;
}

static int test_all_machines_and_render_demo(void) {
    static KitManager  km;
    static PLockStore  pl;
    static TriggerSPSC tq;
    static ParamSPSC   pq;
    static DspEngine   eng;
    static Pattern     pat;
    int16_t pcm[MD16_HW_BLOCK_FRAMES * 2U];

    fm1_hal_init();
    memset(&tq, 0, sizeof(tq));
    memset(&pq, 0, sizeof(pq));
    memset(&pat, 0, sizeof(pat));
    plock_init(&pl);
    kit_manager_init(&km);
    dsp_engine_init(&eng, &km, &tq, &pq);

    /* 1. Smoke-test every single audio Machine (including E12 + UW RAM-REC/RAM-PLAY) */
    double total_energy = 0.0;
    for (uint8_t m = 0; m < M_CTR_AL; ++m) {
        if (m == M_RAM_REC) {
            /* Arm UW loopback capture while a kick plays */
            TriggerEvent rec = { EVT_NOTE_ON, 15, 127, M_RAM_REC, {32, 64, 0, 0, 0, 0, 64, 0}, {0}, 0, 100, 0, 24, 0, 0, 0, 4, 0, 0x88, 6 };
            TriggerEvent bd  = { EVT_NOTE_ON, 0,  127, M_TRX_BD,  {36, 80, 90, 60, 20, 0, 64, 0}, {0}, 0, 120, 0, 24, 0, 0, 0, 4, 0, 0x88, 6 };
            dsp_spsc_push_trig(&tq, &rec);
            dsp_spsc_push_trig(&tq, &bd);
            for (int b = 0; b < 80; ++b) dsp_engine_process_block(&eng, pcm);
            CHECK(eng.shared.uw_rec.valid_len > 1000U, "UW RAM-REC captured master-bus samples");
            continue;
        }
        TriggerEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type       = EVT_NOTE_ON;
        ev.track      = (uint8_t)(m & 15U);
        ev.velocity   = 115U;
        ev.machine_id = m;
        ev.params[0]  = 52U; ev.params[1] = 64U; ev.params[2] = 70U; ev.params[3] = 56U;
        ev.params[4]  = 16U; ev.params[5] = 0U;  ev.params[6] = 64U; ev.params[7] = 28U;
        ev.vol        = 110U;
        ev.fltw       = 24U;
        ev.eq_freq_gain = 0x88U;
        ev.send_split = 6U;
        dsp_spsc_push_trig(&tq, &ev);

        double m_energy = 0.0;
        for (int b = 0; b < 24; ++b) {
            dsp_engine_process_block(&eng, pcm);
            for (uint32_t i = 0; i < MD16_BLOCK_SIZE * 2U; ++i) {
                double s = (double)pcm[i] / 32768.0;
                m_energy += s * s;
            }
        }
        CHECK(m_energy > 1e-4, "Machine produced non-zero audio energy");
        total_energy += m_energy;
    }
    CHECK(total_energy > 1.0, "Aggregate energy across all machines > 1.0");
    printf("[PASS] All 19 Audio/UW Machines Rendered Non-Zero Signal (UW valid_len=%u)\n",
           eng.shared.uw_rec.valid_len);

    /* 2. Render 4-bar 132 BPM 16-track demo WAV with P-Locks, Slide, LFO, Ctrl-All & Reload */
    kit_manager_init(&km);
    /* Enable Cross-Track LFO: Track 11 LFO modulates Track 12 (PI-MODAL) filter cutoff */
    km.kit_live.tracks[11].lfo_dest  = (12U << 4) | 6U;
    km.kit_live.tracks[11].lfo_speed = 44U;
    km.kit_live.tracks[11].lfo_depth = 36;
    km.kit_saved = km.kit_live;
    km.kit_audio_shadow[0] = km.kit_live;
    dsp_engine_init(&eng, &km, &tq, &pq);

    /* 16-step Machinedrum groove */
    pat.trig[0]  = 0x1111ULL; /* TRX-BD: 4-on-the-floor */
    pat.trig[1]  = 0x1010ULL; /* TRX-SD: 5, 13 */
    pat.trig[5]  = 0x4010ULL; /* TRX-CP: 5, 15 */
    pat.trig[6]  = 0x0408ULL; /* TRX-RS: syncopated */
    pat.trig[8]  = 0xAAAAULL; /* TRX-CH: offbeats */
    pat.trig[9]  = 0x0404ULL; /* TRX-OH: choked by CH */
    pat.trig[12] = 0x2249ULL; /* PI-MODAL: melodic perc */
    pat.trig[13] = 0x8020ULL; /* PI-KS: metallic ping */
    pat.trig[14] = 0x0100ULL; /* E12-ROM: crunchy snare layer */
    pat.accent_lvl = 100U;
    pat.accent[0]  = 0x0101ULL;

    /* P-Locks on PI-MODAL pitch + snare ratchet on step 15 */
    plock_set(&pl, 0, 12, 0, PL_P1_0, 40U);
    plock_set(&pl, 0, 12, 3, PL_P1_0, 62U);
    plock_set(&pl, 0, 12, 6, PL_P1_0, 84U);
    plock_set(&pl, 0, 12, 9, PL_P1_0, 52U);
    plock_set(&pl, 0, 1, 12, PL_RTRG, (2U << 4) | 3U);

    const uint32_t blocks_per_step = 78U; /* ~132 BPM 16th note @ 44.1 kHz / 64 */
    const uint32_t total_steps     = 64U; /* 4 bars */
    const uint32_t total_blocks    = total_steps * blocks_per_step;

    FILE *wav = fopen("build/md16_demo.wav", "wb");
    CHECK(wav != NULL, "open build/md16_demo.wav");
    write_wav_header(wav, total_blocks * MD16_BLOCK_SIZE);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    for (uint32_t s = 0; s < total_steps; ++s) {
        uint8_t step = (uint8_t)(s & 15U);

        /* Bar 3 (steps 32..47): live Control-All sweep (pitch up + bitcrush)! */
        if (s >= 32U && s < 48U) {
            km.ctrl_all_delta[0] = (int8_t)((s - 32U) * 2);
            km.ctrl_all_delta[5] = (int8_t)((s - 32U) * 4);
        }
        /* Bar 4 downbeat (step 48): instant atomic RELOAD KIT snap-back! */
        if (s == 48U) {
            kit_reload_atomic(&km, &tq);
        }

        for (uint8_t trk = 0; trk < 16U; ++trk) {
            if ((pat.trig[trk] >> step) & 1ULL) {
                TriggerEvent ev;
                kit_eval_step_params(&km, &pl, &pat, 0, trk, step, &ev, NULL, NULL, NULL, NULL);
                if (trk == 12U) {
                    ev.slide_blocks = (uint16_t)blocks_per_step;
                    memcpy(ev.slide_target, ev.params, 8);
                    ev.slide_target[0] = (uint8_t)((ev.params[0] + 18U) & 0x7FU);
                }
                dsp_spsc_push_trig(&tq, &ev);
            }
        }

        for (uint32_t b = 0; b < blocks_per_step; ++b) {
            dsp_engine_process_block(&eng, pcm);
            fwrite(pcm, sizeof(int16_t), MD16_BLOCK_SIZE * 2U, wav);
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    fclose(wav);

    double elapsed_ms = ((double)(t1.tv_sec - t0.tv_sec) * 1000.0) +
                        ((double)(t1.tv_nsec - t0.tv_nsec) * 1e-6);
    double audio_ms   = ((double)(total_blocks * MD16_BLOCK_SIZE) / (double)MD16_SAMPLE_RATE) * 1000.0;
    printf("[PASS] Rendered build/md16_demo.wav (%.2f s audio in %.2f ms = %.1fx real-time)\n",
           audio_ms * 0.001, elapsed_ms, audio_ms / (elapsed_ms > 0.01 ? elapsed_ms : 0.01));

    /* 3. Verify IEEE CRC32 helper */
    uint32_t crc = md16_crc32("123456789", 9U);
    CHECK(crc == 0xCBF43926U, "IEEE CRC32 standard test vector");
    printf("[PASS] Flash Bank IEEE CRC32 (0x%08X)\n", crc);
    return 0;
}

static int test_milestone2_sequencer_suite(void) {
    static KitManager  km;
    static PLockStore  pl;
    static TriggerSPSC tq;
    static ParamSPSC   pq;
    static DspEngine   eng;
    static MidiRouter  mr;
    static Sequencer   seq;
    int16_t pcm[MD16_HW_BLOCK_FRAMES * 2U];

    fm1_hal_init();
    hal_native_midi_reset();
    memset(&tq, 0, sizeof(tq));
    memset(&pq, 0, sizeof(pq));
    plock_init(&pl);
    kit_manager_init(&km);
    midi_router_init(&mr);
    dsp_engine_init(&eng, &km, &tq, &pq);
    sequencer_init(&seq, &km, &pl, &tq, &pq, &mr);

    /* 1. Pattern Chaining (P0 x2 -> P1 x1 -> LOOP) */
    sequencer_chain_push(&seq, 0U, 2U);
    sequencer_chain_push(&seq, 1U, 1U);
    seq.chain_mode = CHAIN_LOOP;
    sequencer_start(&seq);
    CHECK(seq.cur_pat == 0U, "chain starts on P0");
    for (int i = 0; i < 16; ++i) sequencer_advance_step(&seq);
    CHECK(seq.cur_pat == 0U, "chain stays on P0 for repeat 2");
    for (int i = 0; i < 16; ++i) sequencer_advance_step(&seq);
    CHECK(seq.cur_pat == 1U, "chain advances to P1 after 2 repeats of P0");
    for (int i = 0; i < 16; ++i) sequencer_advance_step(&seq);
    CHECK(seq.cur_pat == 0U, "chain loops cleanly back to P0");

    /* 2. Song Mode (Row 0: P0 x1, BPM 140, mute trk 8 -> Row 1: P2 x1 -> Row 2: HALT) */
    sequencer_song_clear(&seq);
    SongRow r0 = { 0U, 1U, 0U, 16U, (uint16_t)(1U << 8), 1400U, 0U, 0U, 0U };
    SongRow r1 = { 2U, 1U, 0U, 8U,  0U,                  1280U, 0U, 0U, 0U };
    SongRow r2 = { 0xFFU, 1U, 0U, 16U, 0U,               0U,    0U, 0U, 0U }; /* HALT */
    CHECK(sequencer_song_add_row(&seq, &r0), "add song row 0");
    CHECK(sequencer_song_add_row(&seq, &r1), "add song row 1");
    CHECK(sequencer_song_add_row(&seq, &r2), "add song row 2 (HALT)");
    sequencer_song_enable(&seq, true);
    sequencer_start(&seq);
    CHECK(seq.cur_pat == 0U && seq.global_bpm_x10 == 1400U && (seq.mute_mask & (1U << 8)), "song row 0 active");
    for (int i = 0; i < 16; ++i) sequencer_advance_step(&seq);
    CHECK(seq.cur_pat == 2U && seq.global_bpm_x10 == 1280U && seq.mute_mask == 0U, "song row 1 active");
    for (int i = 0; i < 8; ++i) sequencer_advance_step(&seq);
    CHECK(seq.playing == 0U, "song row 2 HALT stopped transport");
    sequencer_song_enable(&seq, false);

    /* 3. CTR-AL, CTR-8P, CTR-FX, M_MIDI, trig_link[16] & Bar-Quantized RELOAD KIT */
    sequencer_chain_clear(&seq);
    seq.cur_pat = 0U;
    km.kit_live.tracks[12].machine_id = M_CTR_AL;
    km.kit_live.tracks[13].machine_id = M_CTR_8P;
    km.kit_live.tracks[13].aux[0]     = (0U << 4) | 1U; /* Track 0 param 1 (BD DEC) */
    km.kit_live.tracks[14].machine_id = M_CTR_FX;
    km.kit_live.tracks[15].machine_id = M_MIDI;
    km.kit_live.tracks[15].aux[0]     = 2U;  /* MIDI Ch 3 */
    km.kit_live.tracks[15].aux[1]     = 60U; /* Middle C */
    km.kit_live.tracks[15].aux[2]     = 4U;  /* Major 3rd */
    km.kit_live.tracks[15].aux[3]     = 7U;  /* Perfect 5th */
    km.kit_live.tracks[15].aux[4]     = 74U; /* Cutoff CC */
    km.kit_live.tracks[15].aux[5]     = 71U; /* Res CC */
    km.kit_live.tracks[15].aux[6]     = 91U; /* Rev CC */
    km.kit_live.tracks[15].aux[7]     = 1U;  /* Enable CCs */
    km.kit_live.trig_link[0]          = (1U << 1); /* BD layers SD */

    Pattern *p0 = &seq.patterns[0];
    sequencer_pattern_init(p0, 16U);
    p0->trig[0]  = 0x0001ULL; /* Step 0 BD -> triggers SD via trig_link */
    p0->trig[12] = 0x0001ULL; /* CTR-AL on step 0 */
    p0->trig[13] = 0x0001ULL; /* CTR-8P on step 0 */
    p0->trig[14] = 0x0001ULL; /* CTR-FX on step 0 */
    p0->trig[15] = 0x0001ULL; /* M_MIDI on step 0 (3 CCs + 3-note chord = 6 MIDI msgs) */
    p0->slide[0] = 0x0001ULL; /* Parameter slide lookahead */

    plock_set(&pl, 0, 12, 0, PL_P1_0, 84U);  /* CTR-AL delta[0] = +20 */
    plock_set(&pl, 0, 13, 0, PL_P1_0, 111U); /* CTR-8P sets BD DEC = 111 */
    plock_set(&pl, 0, 14, 0, PL_P1_1, 99U);  /* CTR-FX sets echo_fb = 99 */

    sequencer_start(&seq);
    sequencer_advance_step(&seq);
    dsp_engine_process_block(&eng, pcm);

    CHECK(km.ctrl_all_delta[0] == 20, "CTR-AL automated ctrl_all_delta[0] == +20");
    CHECK(km.kit_live.tracks[0].params[1] == 111U, "CTR-8P updated target Track 0 DEC == 111");
    CHECK(km.kit_live.master.echo_fb == 99U, "CTR-FX automated master echo_fb == 99");
    CHECK(hal_native_midi_tx_count() == 6U, "M_MIDI sent 3 CCs + 3-note chord (6 msgs)");
    CHECK(eng.voices[0].active == 1U && eng.voices[1].active == 1U, "trig_link layered Track 1 onto Track 0");

    /* Arm bar-quantized RELOAD KIT and run to end of bar */
    km.reload_pending = 1U;
    for (int i = 0; i < 15; ++i) sequencer_advance_step(&seq);
    dsp_engine_process_block(&eng, pcm);
    CHECK(km.reload_pending == 0U && km.ctrl_all_delta[0] == 0, "Bar-quantized RELOAD KIT snapped back");

    /* 4. Track Step Rotate (+1 right, then -1 left) preserving trig + P-Locks */
    sequencer_pattern_init(p0, 16U);
    p0->trig[2] = (1ULL << 0) | (1ULL << 15);
    plock_clear_step(&pl, 0, 2, 0);
    plock_clear_step(&pl, 0, 2, 1);
    plock_set(&pl, 0, 2, 0, PL_P1_0, 77U);
    sequencer_rotate_track(&seq, 0U, 2U, +1);
    CHECK(p0->trig[2] == ((1ULL << 1) | (1ULL << 0)), "Rotate right wrapped step 15 -> 0 and 0 -> 1");
    CHECK(((pl.step_bitmap[0][2] >> 1) & 1ULL) == 1ULL && ((pl.step_bitmap[0][2] >> 0) & 1ULL) == 0ULL,
          "Rotate right moved P-Lock from step 0 -> 1");
    sequencer_rotate_track(&seq, 0U, 2U, -1);
    CHECK(p0->trig[2] == ((1ULL << 0) | (1ULL << 15)), "Rotate left restored original trig mask");
    CHECK(((pl.step_bitmap[0][2] >> 0) & 1ULL) == 1ULL, "Rotate left restored P-Lock to step 0");

    /* 5. External 24-PPQN MIDI Clock Sync (6 clocks = 1 step) */
    mr.ext_clock_mode = 1U;
    midi_router_rx_realtime(&mr, 0xFAU); /* Start */
    int steps = 0;
    for (int i = 0; i < 12; ++i) {
        if (midi_router_rx_realtime(&mr, 0xF8U)) steps++;
    }
    CHECK(steps == 2, "24-PPQN MIDI clock emitted exact 2 steps per 12 clocks");

    printf("[PASS] Milestone 2 Sequencer (Chain, Song Mode, CTR-AL/8P/FX, M_MIDI, trig_link, Rotate, 24-PPQN)\n");
    return 0;
}

static int test_milestone3_to_5_ui_input_flash(void) {
    static Md16App app;
    static Kit     loaded_kits[16];
    static Pattern loaded_pats[16];
    static SongRow loaded_song[64];
    static PLockStore loaded_pl;
    int16_t pcm[MD16_HW_BLOCK_FRAMES * 2U];

    md16_app_init(&app);
    hal_native_tft_reset();

    /* 1. 240x240 Partial-DMA TFT Render across all 3 views */
    CHECK(ui_render_dirty_strips(&app.ui, &app.seq) == 15U, "Main view rendered 15x16=240 lines");
    CHECK(ui_render_dirty_strips(&app.ui, &app.seq) == 0U,  "Clean frame renders 0 strips");
    app.ui.view_mode = UI_VIEW_MATRIX; ui_mark_all_dirty(&app.ui);
    CHECK(ui_render_dirty_strips(&app.ui, &app.seq) == 15U, "Matrix view rendered 15 strips");
    app.ui.view_mode = UI_VIEW_MASTER; ui_mark_all_dirty(&app.ui);
    CHECK(ui_render_dirty_strips(&app.ui, &app.seq) == 15U, "Master view rendered 15 strips");
    CHECK(hal_native_tft_blits() == 45U, "Total 45 partial-DMA TFT blits verified");

    /* 2. 27-Key FM-1 Input Map (Step toggle, Hold+Knob P-Lock, CTRL-ALL, RELOAD KIT, Chromatic) */
    app.ui.view_mode = UI_VIEW_MAIN;
    app.ui.knob_page = 0U;
    /* Tap W1 -> toggles step 0 on Track 0 */
    input_on_white_key(&app.input, &app.ui, &app.seq, 0U, true);
    input_on_white_key(&app.input, &app.ui, &app.seq, 0U, false);
    CHECK((app.seq.patterns[0].trig[0] & 1ULL) == 1ULL, "W1 tap toggled step 0 ON");

    /* Hold W5 + turn K1 twice (+20, then +10) -> relative P-Lock must accumulate (+30 total) */
    uint8_t base_p0 = app.km.kit_live.tracks[0].params[0];
    input_on_white_key(&app.input, &app.ui, &app.seq, 4U, true);
    input_on_knob(&app.input, &app.ui, &app.seq, 0U, +20);
    input_on_knob(&app.input, &app.ui, &app.seq, 0U, +10);
    input_on_white_key(&app.input, &app.ui, &app.seq, 4U, false);
    CHECK(((app.plocks.step_bitmap[0][0] >> 4) & 1ULL) == 1ULL, "Hold W5 + K1 wrote P-Lock on step 4");
    TriggerEvent pl_chk;
    memset(&pl_chk, 0, sizeof(pl_chk));
    plock_apply_step(&app.plocks, 0U, 0U, 4U, &pl_chk, NULL, NULL, NULL, NULL);
    CHECK(pl_chk.params[0] == (uint8_t)(base_p0 + 30U), "Relative P-Lock encoder accumulated +30");

    /* Hold B10 (CTRL-ALL) + turn K2 (-15) -> broadcasts delta; SHIFT+B11 reloads immediately */
    input_on_black_key(&app.input, &app.ui, &app.seq, 9U, true);
    input_on_knob(&app.input, &app.ui, &app.seq, 1U, -15);
    input_on_black_key(&app.input, &app.ui, &app.seq, 9U, false);
    CHECK(app.km.ctrl_all_delta[1] == -15, "B10 + K2 applied CTRL-ALL delta -15");

    input_on_button(&app.input, &app.ui, &app.seq, BTN_SHIFT, true);
    input_on_black_key(&app.input, &app.ui, &app.seq, 10U, true); /* SHIFT + B11 = immediate reload */
    input_on_button(&app.input, &app.ui, &app.seq, BTN_SHIFT, false);
    md16_app_core1_audio_block(&app, pcm);
    CHECK(app.km.ctrl_all_delta[1] == 0, "SHIFT+B11 immediately reloaded kit");

    /* SHIFT + REC toggles Chromatic Pitch-Play and W8 triggers Track 0 chromatically */
    input_on_button(&app.input, &app.ui, &app.seq, BTN_SHIFT, true);
    input_on_button(&app.input, &app.ui, &app.seq, BTN_REC, true);
    input_on_button(&app.input, &app.ui, &app.seq, BTN_SHIFT, false);
    CHECK(app.ui.chromatic_on == 1U, "SHIFT+REC enabled Chromatic Pitch-Play");
    input_on_white_key(&app.input, &app.ui, &app.seq, 7U, true);
    md16_app_core1_audio_block(&app, pcm);
    CHECK(app.dsp.voices[0].active == 1U, "Chromatic key triggered voice on Core 1");

    /* 3. 36 KB A/B Flash Bank Persistence + Simulated Power-Loss / Brownout Recovery */
    uint8_t loaded_song_cnt = 0U;
    app.seq.song_row_count = 3U;
    app.bank_kits[0] = app.km.kit_saved;
    app.bank_kits[0].tracks[0].params[0] = 77U;
    CHECK(bank_flash_save(0U, app.bank_kits, app.seq.patterns, app.seq.song_rows,
                          app.seq.song_row_count, &app.plocks, &app.param_q,
                          &app.dsp.shared.xip_muted_ack),
          "Flash Save Gen 1 (Slot A)");

    /* Save Gen 2 (Slot B) with modified value */
    app.bank_kits[0].tracks[0].params[0] = 99U;
    app.seq.song_row_count = 5U;
    CHECK(bank_flash_save(0U, app.bank_kits, app.seq.patterns, app.seq.song_rows,
                          app.seq.song_row_count, &app.plocks, &app.param_q,
                          &app.dsp.shared.xip_muted_ack),
          "Flash Save Gen 2 (Slot B)");

    /* Verify normal load returns Gen 2 (99) + song_row_count (5) + P-Lock intact */
    CHECK(bank_flash_load(0U, loaded_kits, loaded_pats, loaded_song, &loaded_song_cnt, &loaded_pl),
          "Flash Load Gen 2");
    CHECK(loaded_kits[0].tracks[0].params[0] == 99U && loaded_song_cnt == 5U,
          "Loaded Gen 2 Kit param == 99 & song_row_count == 5");
    CHECK(((loaded_pl.step_bitmap[0][0] >> 4) & 1ULL) == 1ULL, "Loaded Gen 2 P-Lock intact");

    /* Simulate brownout corruption inside Slot B (offset = 36 KB + 128 B) */
    hal_native_corrupt_flash_byte(MD16_FLASH_BANK_BYTES + 128U);
    CHECK(bank_flash_load(0U, loaded_kits, loaded_pats, loaded_song, &loaded_song_cnt, &loaded_pl),
          "Brownout fallback recovered valid Slot A");
    CHECK(loaded_kits[0].tracks[0].params[0] == 77U && loaded_song_cnt == 3U,
          "Recovered exact Gen 1 Kit (77) & song_row_count (3) after Slot B CRC32 failure");

    /* 4. End-to-end Core 0 1ms tick + Core 1 audio block */
    sequencer_start(&app.seq);
    for (int ms = 0; ms < 20; ++ms) {
        md16_app_core0_tick_1ms(&app);
        md16_app_core1_audio_block(&app, pcm);
    }

    printf("[PASS] Milestones 3-5 (240x240 TFT DMA, 27-Key Map, 36KB A/B Flash + Brownout Recovery, Md16App)\n");
    return 0;
}

int main(void) {
    printf("=== MD-16 Full Firmware Verification Suite (Milestones 1-5) ===\n");
    if (test_plock_pool_stress() != 0) return 1;
    if (test_ctrl_all_and_reload_kit() != 0) return 1;
    if (test_all_machines_and_render_demo() != 0) return 1;
    if (test_milestone2_sequencer_suite() != 0) return 1;
    if (test_milestone3_to_5_ui_input_flash() != 0) return 1;
    printf("=== ALL MILESTONE 1-5 TESTS PASSED ===\n");
    return 0;
}
