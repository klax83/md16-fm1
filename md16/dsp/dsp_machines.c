/**
 * @file dsp_machines.c
 * @brief Zero-allocation DSP implementations for all MD-16 audio Machines.
 *
 * Families:
 *   - TRX (8): BD, SD, CH, OH, CP, TOM, CB, RS
 *   - EFM (4): BD, SD, HH, PERC
 *   - PI  (2): MODAL, KS (4-line shared static pool)
 *   - GND (3): SIN, NS, IMP
 *   - E12 (1): 8-bit u-law Flash ROM drum transients + Reverse + XIP mute guard
 *   - UW  (2): RAM-REC (singleton master-bus capture), RAM-PLAY (pitch/slice/rev)
 */
#include "dsp_machines.h"
#include "dsp_math.h"
#include "e12_rom.h"
#include <string.h>

MD16_AUDIO_DATA static const float g_ch_ratios[6]  = { 1.0f, 1.483f, 1.932f, 2.546f, 2.630f, 3.841f };
MD16_AUDIO_DATA static const float g_efm_ratios[7] = { 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f };
MD16_AUDIO_DATA static const float g_efm_inharm[5] = { 1.414f, 1.732f, 2.236f, 2.718f, 3.1415f };

/* MDX X.11 NFX-UC 12 Chord Voicings (4-voice semitone offsets from root) */
MD16_AUDIO_DATA static const int8_t g_nfx_chords[12][4] = {
    { 0,  0,  0, 12 }, /* 0: Unison + Oct */
    { 0,  7, 12, 19 }, /* 1: Power 5th */
    { 0, 12, 24,  7 }, /* 2: Octave Stack */
    { 0,  4,  7, 12 }, /* 3: Major */
    { 0,  3,  7, 12 }, /* 4: Minor */
    { 0,  4,  7, 11 }, /* 5: Maj7 */
    { 0,  3,  7, 10 }, /* 6: Min7 */
    { 0,  4,  7, 10 }, /* 7: Dom7 */
    { 0,  5,  7, 12 }, /* 8: Sus4 */
    { 0,  3,  6, 12 }, /* 9: Dim */
    { 0,  4,  8, 12 }, /* 10: Aug */
    { 0,  3,  7, 14 }  /* 11: Min9 */
};

/* Exact 12-TET concert-pitch MIDI note frequency LUT (MDX X.11 Tonal Mode, A4=440 Hz @ 69) */
MD16_AUDIO_DATA static const float g_midi_hz[128] = {
       8.176f,    8.662f,    9.177f,    9.723f,   10.301f,   10.913f,   11.562f,   12.250f,
      12.978f,   13.750f,   14.568f,   15.434f,   16.352f,   17.324f,   18.354f,   19.445f,
      20.602f,   21.827f,   23.125f,   24.500f,   25.957f,   27.500f,   29.135f,   30.868f,
      32.703f,   34.648f,   36.708f,   38.891f,   41.203f,   43.654f,   46.249f,   48.999f,
      51.913f,   55.000f,   58.270f,   61.735f,   65.406f,   69.296f,   73.416f,   77.782f,
      82.407f,   87.307f,   92.499f,   97.999f,  103.826f,  110.000f,  116.541f,  123.471f,
     130.813f,  138.591f,  146.832f,  155.563f,  164.814f,  174.614f,  184.997f,  195.998f,
     207.652f,  220.000f,  233.082f,  246.942f,  261.626f,  277.183f,  293.665f,  311.127f,
     329.628f,  349.228f,  369.994f,  391.995f,  415.305f,  440.000f,  466.164f,  493.883f,
     523.251f,  554.365f,  587.330f,  622.254f,  659.255f,  698.456f,  739.989f,  783.991f,
     830.609f,  880.000f,  932.328f,  987.767f, 1046.502f, 1108.731f, 1174.659f, 1244.508f,
    1318.510f, 1396.913f, 1479.978f, 1567.982f, 1661.219f, 1760.000f, 1864.655f, 1975.533f,
    2093.005f, 2217.461f, 2349.318f, 2489.016f, 2637.020f, 2793.826f, 2959.955f, 3135.963f,
    3322.438f, 3520.000f, 3729.310f, 3951.066f, 4186.009f, 4434.922f, 4698.636f, 4978.032f,
    5274.041f, 5587.652f, 5919.911f, 6271.927f, 6644.875f, 7040.000f, 7458.620f, 7902.133f,
    8372.018f, 8869.844f, 9397.273f, 9956.063f,10548.082f,11175.303f,11839.822f,12543.854f
};

/* Ultra-fast 8-wave morphing polyphonic oscillator (1 sin_fast + Chebyshev, 0 phase jumps!) */
MD16_AT_RAM static float md16_wave_sample(float ph, float morph_0_7) {
    int w0 = (int)morph_0_7;
    if (w0 < 0) w0 = 0;
    if (w0 > 6) w0 = 6;
    float frac = morph_0_7 - (float)w0;

    float s1  = sin_fast(ph);
    float s1sq = s1 * s1;
    float c2  = 1.0f - 2.0f * s1sq;             /* Exact 2nd harmonic (zero extra sin_fast!) */
    float s3  = s1 * (3.0f - 4.0f * s1sq);      /* Exact 3rd harmonic */
    float tri = 1.0f - 4.0f * md16_fabsf(ph - 0.5f);
    float saw = 2.0f * ph - 1.0f;
    float sqr = (ph < 0.5f) ? 0.75f : -0.75f;

    float a = 0.0f, b = 0.0f;
    switch (w0) {
        case 0: a = s1;                              b = tri;                             break; /* Sine -> Tri */
        case 1: a = tri;                             b = 0.65f * s1 + 0.35f * saw;        break; /* Tri -> Warm Saw */
        case 2: a = 0.65f * s1 + 0.35f * saw;        b = 0.55f * s1 + 0.45f * sqr;        break; /* Warm Saw -> Hollow Sq */
        case 3: a = 0.55f * s1 + 0.45f * sqr;        b = 0.60f * s1 + 0.30f * c2 - 0.15f * s3; break; /* Sq -> FM Bell */
        case 4: a = 0.60f * s1 + 0.30f * c2 - 0.15f * s3; b = 0.55f * s1 + 0.35f * s3;    break; /* Bell -> Formant */
        case 5: a = 0.55f * s1 + 0.35f * s3;         b = 0.50f * tri + 0.35f * c2 + 0.20f * s3; break; /* Formant -> Glass */
        default:a = 0.50f * tri + 0.35f * c2 + 0.20f * s3; b = 0.65f * s1 + 0.35f * c2;   break; /* Glass -> Organ */
    }
    return a + frac * (b - a);
}

void dsp_machines_init(MachineSharedMem *mem) {
    memset(mem, 0, sizeof(*mem));
    for (uint32_t i = 0; i < MD16_KS_POOL_COUNT; ++i) {
        mem->ks_owner[i] = 0xFFU;
    }
    e12_rom_init();
}

MD16_AT_RAM static uint8_t alloc_ks_slot(MachineSharedMem *mem, uint8_t track_idx, TrackDSP *v) {
    /* Reuse existing slot owned by this track if present */
    for (uint8_t i = 0; i < MD16_KS_POOL_COUNT; ++i) {
        if (mem->ks_owner[i] == track_idx) {
            mem->ks_voice[i] = v;
            return i;
        }
    }
    /* Find free slot */
    for (uint8_t i = 0; i < MD16_KS_POOL_COUNT; ++i) {
        if (mem->ks_owner[i] == 0xFFU) {
            mem->ks_owner[i] = track_idx;
            mem->ks_voice[i] = v;
            return i;
        }
    }
    /* Deterministic steal: cleanly silence evicted voice before overwriting buffer */
    uint8_t slot = track_idx & (MD16_KS_POOL_COUNT - 1U);
    if (mem->ks_voice[slot] && mem->ks_voice[slot] != v) {
        mem->ks_voice[slot]->active  = 0U;
        mem->ks_voice[slot]->ks_slot = 0xFFU;
    }
    mem->ks_owner[slot] = track_idx;
    mem->ks_voice[slot] = v;
    return slot;
}

MD16_AT_RAM void dsp_machine_trigger(TrackDSP *v, uint8_t track_idx, MachineSharedMem *mem) {
    /* Release KS slot if track switched away from M_PI_KS */
    if (v->machine_id != M_PI_KS && v->ks_slot < MD16_KS_POOL_COUNT) {
        if (mem->ks_voice[v->ks_slot] == v) {
            mem->ks_owner[v->ks_slot] = 0xFFU;
            mem->ks_voice[v->ks_slot] = NULL;
        }
        v->ks_slot = 0xFFU;
    }

    uint8_t was_idle = (v->active == 0U);
    v->active      = 1U;
    v->age_samples = 0U;
    v->choke_gain  = 1.0f;
    v->amp_env     = 1.0f;
    v->aux_env     = 1.0f;
    v->z1 = v->z2 = v->z3 = v->z4 = 0.0f;
    v->burst_idx   = 0U;
    v->burst_timer = 0U;
    for (int i = 0; i < 6; ++i) v->phase[i] = 0.0f;
    if (was_idle || v->machine_id == M_GND_IMP) {
        v->fx.smooth_vol = (float)v->vol * (1.0f / 127.0f);
    }

    const uint8_t p0 = v->eff_params[0];
    const uint8_t p2 = v->eff_params[2];
    const uint8_t p3 = v->eff_params[3];

    if (v->machine_id == M_PI_KS) {
        uint8_t slot = alloc_ks_slot(mem, track_idx, v);
        v->ks_slot = slot;
        float freq = g_midi_hz[p0 & 0x7FU];
        if (freq < 58.0f) freq = 58.0f;
        if (freq > 1800.0f) freq = 1800.0f;
        uint32_t len = (uint32_t)((float)MD16_SAMPLE_RATE / freq);
        if (len < 16U) len = 16U;
        if (len >= MD16_KS_LINE_LEN) len = MD16_KS_LINE_LEN - 1U;
        v->burst_timer = (uint16_t)len;
        v->burst_idx   = 0U;
        float bright = (float)p3 * (1.0f / 127.0f);
        float lp = 0.0f;
        for (uint32_t i = 0; i < len; ++i) {
            float n = noise_white(&v->rng_state);
            lp += (0.15f + 0.85f * bright) * (n - lp);
            mem->ks_buf[slot][i] = lp;
        }
    } else if (v->machine_id == M_E12_ROM) {
        if (mem->xip_mute) {
            v->active = 0U;
            return;
        }
        const E12Sample *smp = e12_rom_get((uint8_t)(p0 & 0x3FU));
        uint8_t rev = (p0 >= 64U) ? 1U : 0U;
        uint32_t start = ((uint32_t)p2 * (smp->length * 9U / 10U)) / 127U;
        v->sample_pos_q16 = rev ? ((smp->length - 1U - start) << 16) : (start << 16);
    } else if (v->machine_id == M_RAM_REC) {
        /* Singleton UW capture arm: MODE < 64 = INT master bus, MODE >= 64 = EXT USB/BT audio in */
        mem->uw_rec.active      = 1U;
        mem->uw_rec.armed_trk   = track_idx;
        mem->uw_rec.src_ext     = (p3 >= 64U) ? 1U : 0U;
        mem->uw_rec.write_pos   = 0U;
        mem->uw_rec.valid_len   = 0U;
        mem->uw_rec.lpf_z1      = 0.0f;
        mem->uw_rec.lpf_z2      = 0.0f;
        uint32_t len = 2048U + ((uint32_t)p0 * (MD16_UW_BUF_LEN - 2048U)) / 127U;
        mem->uw_rec.len_samples = len;
        v->active               = 0U; /* RAM-REC produces no direct voice audio */
    } else if (v->machine_id == M_RAM_PLAY) {
        uint32_t valid = mem->uw_rec.valid_len;
        if (valid < 64U) {
            v->active = 0U;
            return;
        }
        /* SPS-1 UW+ MKII authentic STRT / END slicing: STRT > END auto-reverses! */
        uint32_t start = ((uint32_t)p2 * (valid - 1U)) / 127U;
        v->sample_pos_q16 = start << 16;
    } else if (md16_is_ctrl_or_midi(v->machine_id)) {
        /* Control / MIDI machines emit no Core 1 audio */
        v->active = 0U;
    }
}

/* Continuous fractional 12-TET MIDI note -> Hz via linear LUT interpolation */
static inline float md16_midi_hz_f(float note_f) {
    if (note_f <= 0.0f) return g_midi_hz[0];
    if (note_f >= 127.0f) return g_midi_hz[127];
    uint8_t idx = (uint8_t)note_f;
    float frac = note_f - (float)idx;
    return g_midi_hz[idx] + frac * (g_midi_hz[idx + 1U] - g_midi_hz[idx]);
}

MD16_AT_RAM float dsp_machine_sample(TrackDSP *v, MachineSharedMem *mem) {
    if (!v->active) return 0.0f;

    const float inv_sr = 1.0f / (float)MD16_SAMPLE_RATE;
    /* Silky per-sample pitch smoothing (44.1 kHz, ~5 ms slew: zero zipper / stair-step!) */
    v->pitch_f += (v->pitch_target - v->pitch_f) * 0.0045f;
    const float   p0f = v->pitch_f;
    const uint8_t p0  = v->eff_params[0];
    const uint8_t p1  = v->eff_params[1];
    const uint8_t p2  = v->eff_params[2];
    const uint8_t p3  = v->eff_params[3];
    (void)p0;

    float out = 0.0f;

    switch (v->machine_id) {
        /* ==================== TRX FAMILY ==================== */
        case M_TRX_BD: {
            float f0    = param_exp_map_f(p0f, 28.0f, 320.0f);
            float dec   = decay_coeff_ms(45.0f + (float)p1 * (float)p1 * 0.195f);
            float swp   = (float)p2 * (1.0f / 127.0f) * 12.0f;
            float click = (float)p3 * (1.0f / 127.0f);
            float freq  = f0 * (1.0f + swp * v->aux_env * v->aux_env);
            v->phase[0] += freq * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            /* Clean punchy beater transient -> extreme gabber drive at top */
            float beater = (v->age_samples < 64U)
                             ? (sin_fast((float)v->age_samples * 0.045f) * (1.0f - (float)v->age_samples * (1.0f / 64.0f)) * click * 1.15f)
                             : 0.0f;
            out = tanh_fast((sin_fast(v->phase[0]) + beater) * (1.15f + 4.35f * click * click)) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9962f;
            break;
        }
        case M_TRX_SD: {
            float f0   = param_exp_map_f(p0f, 90.0f, 780.0f);
            float dec  = decay_coeff_ms(40.0f + (float)p1 * (float)p1 * 0.145f);
            float snap = (float)p2 * (1.0f / 127.0f);
            float tone = param_exp_map(p3, 600.0f, 13500.0f);
            v->phase[0] += (f0 * (1.0f + 0.65f * v->aux_env)) * inv_sr;
            v->phase[1] += (f0 * 1.49f) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float body = (sin_fast(v->phase[0]) + 0.45f * sin_fast(v->phase[1])) * v->aux_env * 0.75f;
            SvfState bp_st = { v->z1, v->z2 };
            float bp = 0.0f;
            float g = md16_clampf(tone * inv_sr * MD16_PI, 0.03f, 1.05f);
            svf_process(&bp_st, noise_white(&v->rng_state), g, 0.95f, NULL, &bp, NULL);
            v->z1 = bp_st.ic1eq; v->z2 = bp_st.ic2eq;
            out = tanh_fast((body * (1.0f - 0.35f * snap) + bp * snap * 1.65f * v->amp_env) * 1.25f);
            v->amp_env *= dec;
            v->aux_env *= 0.9965f;
            break;
        }
        case M_TRX_CH:
        case M_TRX_OH: {
            float f0   = param_exp_map_f(p0f, 140.0f, 2400.0f);
            float ms   = (v->machine_id == M_TRX_CH)
                           ? (15.0f + (float)p1 * (float)p1 * 0.052f)
                           : (80.0f + (float)p1 * (float)p1 * 0.230f);
            float dec  = decay_coeff_ms(ms);
            float metl = (float)p2 * (1.0f / 127.0f);
            float cut  = param_exp_map(p3, 1200.0f, 15000.0f);
            float bank = 0.0f;
            for (int i = 0; i < 6; ++i) {
                v->phase[i] += f0 * g_ch_ratios[i] * inv_sr;
                if (v->phase[i] >= 1.0f) v->phase[i] -= 1.0f;
                bank += (v->phase[i] < 0.5f) ? 0.166f : -0.166f;
            }
            float raw = bank * (0.75f * metl) + noise_white(&v->rng_state) * (0.85f - 0.35f * metl);
            SvfState hp_st = { v->z1, v->z2 };
            float hp = 0.0f;
            float g = md16_clampf(cut * inv_sr * MD16_PI, 0.08f, 1.25f);
            svf_process(&hp_st, raw, g, 0.85f, NULL, NULL, &hp);
            v->z1 = hp_st.ic1eq; v->z2 = hp_st.ic2eq;
            out = hp * v->amp_env * 0.90f;
            v->amp_env *= dec;
            break;
        }
        case M_TRX_CP: {
            float tone   = param_exp_map_f(p0f, 350.0f, 8500.0f);
            float dec    = decay_coeff_ms(60.0f + (float)p1 * (float)p1 * 0.180f);
            uint16_t sp  = (uint16_t)(132U + ((uint32_t)p2 * 1850U) / 127U); /* 3..45 ms */
            uint16_t cnt = (uint16_t)(3U + ((uint32_t)p3 * 5U) / 127U);      /* 3..8 bursts */
            if (v->burst_idx < cnt) {
                if (v->burst_timer == 0U) {
                    v->aux_env = 1.0f;
                    v->burst_timer = sp;
                    v->burst_idx++;
                } else {
                    v->burst_timer--;
                }
                v->aux_env *= 0.992f;
            } else {
                v->aux_env = v->amp_env;
                v->amp_env *= dec;
            }
            SvfState bp_st = { v->z1, v->z2 };
            float bp = 0.0f;
            float g = md16_clampf(tone * inv_sr * MD16_PI, 0.02f, 1.05f);
            svf_process(&bp_st, noise_white(&v->rng_state), g, 0.42f, NULL, &bp, NULL);
            v->z1 = bp_st.ic1eq; v->z2 = bp_st.ic2eq;
            out = bp * 2.2f * (v->burst_idx < cnt ? v->aux_env : v->amp_env);
            break;
        }
        case M_TRX_TOM: {
            float f0   = param_exp_map_f(p0f, 38.0f, 950.0f);
            float dec  = decay_coeff_ms(60.0f + (float)p1 * (float)p1 * 0.180f);
            float swp  = (float)p2 * (1.0f / 127.0f) * 6.5f;
            float skin = (float)p3 * (1.0f / 127.0f);
            float freq = f0 * (1.0f + swp * v->aux_env);
            v->phase[0] += freq * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            float sig = sin_fast(v->phase[0]) + skin * 0.65f * sin_fast(v->phase[0] * 1.58f);
            if (v->age_samples < 176U) sig += noise_white(&v->rng_state) * 0.35f * skin;
            out = tanh_fast(sig * (1.0f + 2.8f * skin)) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9975f;
            break;
        }
        case M_TRX_CB: {
            float f0   = param_exp_map_f(p0f, 180.0f, 2400.0f);
            float dec  = decay_coeff_ms(30.0f + (float)p1 * (float)p1 * 0.135f);
            float detn = 1.10f + (float)p2 * (1.50f / 127.0f);
            v->phase[0] += f0 * inv_sr;
            v->phase[1] += (f0 * detn) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float sq = ((v->phase[0] < 0.5f) ? 0.5f : -0.5f) + ((v->phase[1] < 0.5f) ? 0.5f : -0.5f);
            SvfState bp_st = { v->z1, v->z2 };
            float bp = 0.0f;
            float g = md16_clampf((f0 * 1.25f) * inv_sr * MD16_PI, 0.02f, 1.05f);
            float k = 0.12f + (float)p3 * (0.75f / 127.0f);
            svf_process(&bp_st, sq, g, k, NULL, &bp, NULL);
            v->z1 = bp_st.ic1eq; v->z2 = bp_st.ic2eq;
            out = bp * 1.8f * (0.35f * v->aux_env + 0.65f * v->amp_env);
            v->amp_env *= dec;
            v->aux_env *= 0.992f;
            break;
        }
        case M_TRX_RS: {
            float f0   = param_exp_map_f(p0f, 200.0f, 1800.0f);
            float dec  = decay_coeff_ms(12.0f + (float)p1 * (float)p1 * 0.055f);
            float clck = (float)p2 * (1.0f / 127.0f);
            float tune = 2.0f + (float)p3 * (3.2f / 127.0f);
            float exc  = (v->age_samples < 12U) ? (1.0f + clck * 2.0f * noise_white(&v->rng_state)) : 0.0f;
            SvfState r1 = { v->z1, v->z2 };
            SvfState r2 = { v->z3, v->z4 };
            float b1 = 0.0f, b2 = 0.0f;
            float g1 = md16_clampf(f0 * inv_sr * MD16_PI, 0.02f, 0.95f);
            float g2 = md16_clampf((f0 * tune) * inv_sr * MD16_PI, 0.04f, 1.05f);
            svf_process(&r1, exc, g1, 0.06f, NULL, &b1, NULL);
            svf_process(&r2, exc, g2, 0.10f, NULL, &b2, NULL);
            v->z1 = r1.ic1eq; v->z2 = r1.ic2eq;
            v->z3 = r2.ic1eq; v->z4 = r2.ic2eq;
            out = tanh_fast((b1 + 0.7f * b2) * 2.8f) * v->amp_env;
            v->amp_env *= dec;
            break;
        }

        /* ==================== EFM FAMILY ==================== */
        case M_EFM_BD: {
            float f0  = param_exp_map_f(p0f, 25.0f, 420.0f);
            float dec = decay_coeff_ms(50.0f + (float)p1 * (float)p1 * 0.210f);
            float idx = (float)p2 * (24.0f / 127.0f);
            float rat = g_efm_ratios[(p3 * 6U) / 127U];
            float fc  = f0 * (1.0f + 3.5f * v->aux_env);
            v->phase[0] += fc * inv_sr;
            v->phase[1] += (fc * rat) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float mod = sin_fast(v->phase[1]) * idx * v->aux_env * 0.16f;
            out = sin_fast(v->phase[0] + mod) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9965f;
            break;
        }
        case M_EFM_SD: {
            float f0   = param_exp_map_f(p0f, 70.0f, 950.0f);
            float dec  = decay_coeff_ms(40.0f + (float)p1 * (float)p1 * 0.160f);
            float idx  = (float)p2 * (32.0f / 127.0f);
            float fdbk = (float)p3 * (2.2f / 127.0f);
            v->phase[0] += f0 * inv_sr;
            v->phase[1] += (f0 * 2.718f) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float m_out = sin_fast(v->phase[1] + fdbk * v->z1);
            v->z1 = m_out;
            out = (sin_fast(v->phase[0] + idx * v->aux_env * m_out * 0.16f) + 0.30f * m_out) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9970f;
            break;
        }
        case M_EFM_HH: {
            float f0  = param_exp_map_f(p0f, 140.0f, 4200.0f);
            float dec = decay_coeff_ms(18.0f + (float)p1 * (float)p1 * 0.185f);
            float idx = 2.0f + (float)p2 * (40.0f / 127.0f);
            float rat = g_efm_inharm[(p3 * 4U) / 127U];
            v->phase[0] += f0 * inv_sr;
            v->phase[1] += (f0 * rat) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float m = sin_fast(v->phase[1] + 0.65f * v->z3);
            v->z3 = m;
            float raw = sin_fast(v->phase[0] + idx * m * 0.16f);
            SvfState hp_st = { v->z1, v->z2 };
            float hp = 0.0f;
            svf_process(&hp_st, raw, 0.25f, 0.8f, NULL, NULL, &hp);
            v->z1 = hp_st.ic1eq; v->z2 = hp_st.ic2eq;
            out = hp * v->amp_env;
            v->amp_env *= dec;
            break;
        }
        case M_EFM_PERC: {
            float f0  = md16_midi_hz_f(p0f);
            float dec = decay_coeff_ms(35.0f + (float)p1 * (float)p1 * 0.245f);
            float idx = (float)p2 * (28.0f / 127.0f);
            float rat = (p3 < 64U) ? (0.5f + (float)p3 * (5.5f / 63.0f))
                                   : (1.414f + (float)(p3 - 64U) * (5.5f / 63.0f));
            float fb  = (p3 >= 64U) ? ((float)(p3 - 64U) * (2.0f / 63.0f)) : 0.0f;
            v->phase[0] += f0 * inv_sr;
            v->phase[1] += (f0 * rat) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float m = sin_fast(v->phase[1] + fb * v->z1);
            v->z1 = m;
            out = sin_fast(v->phase[0] + idx * v->aux_env * m * 0.16f) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9985f;
            break;
        }

        /* ==================== PI FAMILY ==================== */
        case M_PI_MODAL: {
            float f0   = md16_midi_hz_f(p0f);
            if (f0 < 40.0f) f0 = 40.0f;
            if (f0 > 4800.0f) f0 = 4800.0f;
            float q_k  = 0.14f - (float)p1 * (0.135f / 127.0f); /* ultra-long metallic ring */
            float mat  = 1.05f + (float)p2 * (4.45f / 127.0f);
            float strk = (float)p3 * (1.0f / 127.0f);
            float exc  = (v->age_samples < 16U)
                           ? ((v->age_samples == 0U ? 1.0f : 0.0f) + noise_white(&v->rng_state) * strk * 1.5f)
                           : 0.0f;
            SvfState r1 = { v->z1, v->z2 };
            SvfState r2 = { v->z3, v->z4 };
            float b1 = 0.0f, b2 = 0.0f;
            float g1 = md16_clampf(f0 * inv_sr * MD16_PI, 0.01f, 0.95f);
            float g2 = md16_clampf((f0 * mat) * inv_sr * MD16_PI, 0.02f, 1.05f);
            svf_process(&r1, exc, g1, q_k, NULL, &b1, NULL);
            svf_process(&r2, exc, g2, q_k * 1.4f, NULL, &b2, NULL);
            v->z1 = r1.ic1eq; v->z2 = r1.ic2eq;
            v->z3 = r2.ic1eq; v->z4 = r2.ic2eq;
            out = tanh_fast((0.65f * b1 + 0.35f * b2) * 1.6f);
            v->amp_env *= decay_coeff_ms(70.0f + (float)p1 * (float)p1 * 0.275f);
            break;
        }
        case M_PI_KS: {
            uint8_t slot = v->ks_slot;
            if (slot >= MD16_KS_POOL_COUNT || v->burst_timer < 16U) {
                v->active = 0U;
                return 0.0f;
            }
            uint16_t len = v->burst_timer;
            uint16_t idx = v->burst_idx;
            float y = mem->ks_buf[slot][idx];
            float damp = 0.04f + (float)p2 * (0.94f / 127.0f);
            float fb   = 0.88f + (float)p1 * (0.1192f / 127.0f);
            v->z1 += damp * (y - v->z1);
            mem->ks_buf[slot][idx] = v->z1 * fb;
            v->burst_idx = (uint16_t)((idx + 1U) >= len ? 0U : (idx + 1U));
            out = y;
            v->amp_env *= decay_coeff_ms(100.0f + (float)p1 * (float)p1 * 0.340f);
            break;
        }

        /* ==================== GND FAMILY (8-Wave Morphing Poly Synth) ==================== */
        case M_GND_SIN: {
            float f0    = md16_midi_hz_f(p0f);
            float inv_d = (float)(127U - p1);
            float dec   = 0.99994f - inv_d * inv_d * 1.45e-7f; /* 0-division smooth 60ms..4.5s decay */
            float morph = (float)p2 * (7.0f / 127.0f);
            v->phase[0] += f0 * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            float raw = (p2 == 0U) ? sin_fast(v->phase[0]) : md16_wave_sample(v->phase[0], morph);
            /* Zero-division warm 1-pole lowpass (K4 = FILTR) — 10x lighter for 6-voice poly! */
            float fc_t  = (float)p3 * (1.0f / 127.0f);
            float alpha = 0.025f + fc_t * fc_t * (0.45f + 0.50f * v->aux_env);
            if (alpha > 0.95f) alpha = 0.95f;
            v->z1 += alpha * (raw - v->z1);
            /* 1.5 ms soft attack ramp prevents onset clicks/buzz when stacking chords */
            float atk = (v->age_samples < 64U) ? ((float)v->age_samples * (1.0f / 64.0f)) : 1.0f;
            out = v->z1 * v->amp_env * atk * 0.48f;
            v->amp_env *= dec;
            v->aux_env *= 0.9965f;
            break;
        }
        case M_GND_NS: {
            float cut = param_exp_map_f(p0f, 60.0f, 15000.0f);
            float dec = decay_coeff_ms(10.0f + (float)p1 * (float)p1 * 0.280f);
            float col = (float)p2 * (1.0f / 127.0f);
            float k   = 1.4f - (float)p3 * (1.35f / 127.0f);
            float nz  = noise_white(&v->rng_state);
            /* Stepped LFSR S&H color when col > 0.5 (up to 64-sample hold!) */
            if (col > 0.5f) {
                uint32_t hold = 1U + (uint32_t)((col - 0.5f) * 128.0f);
                if ((v->age_samples % hold) == 0U) v->z3 = nz;
                nz = v->z3;
            }
            SvfState bp_st = { v->z1, v->z2 };
            float bp = 0.0f;
            float g = md16_clampf(cut * inv_sr * MD16_PI, 0.008f, 1.1f);
            svf_process(&bp_st, nz, g, k, NULL, &bp, NULL);
            v->z1 = bp_st.ic1eq; v->z2 = bp_st.ic2eq;
            out = bp * v->amp_env;
            v->amp_env *= dec;
            break;
        }
        case M_GND_IMP: {
            float pol  = (p0 >= 64U) ? 1.0f : -1.0f;
            uint32_t w = 1U + ((uint32_t)p1 * 7938U) / 127U; /* 0.02..180 ms */
            float ring = (float)p2 * (1.0f / 127.0f);
            float gain = 1.0f + (float)p3 * (11.0f / 127.0f);
            if (v->age_samples < w) {
                v->phase[0] += (220.0f + ring * 6500.0f) * inv_sr;
                if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
                float s = (v->age_samples == 0U) ? pol : (ring * sin_fast(v->phase[0]));
                out = tanh_fast(s * gain);
            } else {
                v->active = 0U;
            }
            break;
        }

        /* ==================== E12 ROM FAMILY ==================== */
        case M_E12_ROM: {
            if (mem->xip_mute) return 0.0f; /* Flash sector erase XIP guard */
            const E12Sample *smp = e12_rom_get((uint8_t)(p0 & 0x3FU));
            uint8_t rev = (p0 >= 64U) ? 1U : 0U;
            /* Base 22.05 kHz -> scaled 0.20x..7.0x by PTCH */
            float rate = 0.10f + (float)p1 * (3.40f / 127.0f);
            uint32_t inc_q16 = (uint32_t)(rate * 65536.0f);
            uint32_t idx = v->sample_pos_q16 >> 16;
            if (idx >= smp->length) {
                v->active = 0U;
                return 0.0f;
            }
            uint32_t idx1 = (idx + 1U < smp->length) ? (idx + 1U) : idx;
            float frac = (float)(v->sample_pos_q16 & 0xFFFFU) * (1.0f / 65536.0f);
            float s0 = e12_ulaw_lut(smp->data[idx]);
            float s1 = e12_ulaw_lut(smp->data[idx1]);
            out = (s0 + frac * (s1 - s0)) * v->amp_env;
            if (rev) {
                if (v->sample_pos_q16 < inc_q16) v->active = 0U;
                else v->sample_pos_q16 -= inc_q16;
            } else {
                v->sample_pos_q16 += inc_q16;
            }
            v->amp_env *= decay_coeff_ms(25.0f + (float)p3 * (float)p3 * 0.215f);
            break;
        }

        /* ==================== UW RAM-PLAY (SPS-1 UW+ STRT/END + Auto-Reverse) ==================== */
        case M_RAM_PLAY: {
            uint32_t valid = mem->uw_rec.valid_len;
            if (valid < 64U) {
                v->active = 0U;
                return 0.0f;
            }
            uint32_t start_pos = ((uint32_t)p2 * (valid - 1U)) / 127U;
            uint32_t end_pos   = ((uint32_t)p3 * (valid - 1U)) / 127U;
            uint8_t  rev       = (p2 > p3) ? 1U : 0U;
            float rate = 0.10f + p0f * (3.40f / 127.0f);
            uint32_t inc_q16 = (uint32_t)(rate * 65536.0f);
            uint32_t idx = v->sample_pos_q16 >> 16;
            if (idx >= valid || (!rev && idx > end_pos && end_pos > start_pos) || (rev && idx < end_pos)) {
                v->active = 0U;
                return 0.0f;
            }
            uint32_t idx1 = (idx + 1U < valid) ? (idx + 1U) : idx;
            float frac = (float)(v->sample_pos_q16 & 0xFFFFU) * (1.0f / 65536.0f);
            float s0 = e12_ulaw_lut(mem->uw_buf[idx]);
            float s1 = e12_ulaw_lut(mem->uw_buf[idx1]);
            out = (s0 + frac * (s1 - s0)) * v->amp_env;
            if (rev) {
                if (v->sample_pos_q16 < inc_q16 || (v->sample_pos_q16 >> 16) <= end_pos) v->active = 0U;
                else v->sample_pos_q16 -= inc_q16;
            } else {
                v->sample_pos_q16 += inc_q16;
                if ((v->sample_pos_q16 >> 16) > end_pos && end_pos > start_pos) v->active = 0U;
            }
            v->amp_env *= decay_coeff_ms(35.0f + (float)(p1 & 0x7FU) * (float)(p1 & 0x7FU) * 0.250f);
            break;
        }

        /* ==================== MDX X.11 EXTENDED MACHINES ==================== */
        case M_NFX_UC: {
            /* 4-Note Chord / Unison Supersaw Stab Synth */
            float root_f = p0f;
            if (root_f < 24.0f) root_f = 24.0f;
            if (root_f > 96.0f) root_f = 96.0f;
            float dec    = decay_coeff_ms(40.0f + (float)p1 * (float)p1 * 0.340f);
            uint8_t ch_i = (uint8_t)(((uint32_t)p2 * 11U) / 127U);
            float detn   = (float)p3 * (0.018f / 127.0f);
            float cut    = param_exp_map(p3, 320.0f, 13000.0f);
            float sum    = 0.0f;
            for (int i = 0; i < 4; ++i) {
                float note_f = root_f + (float)g_nfx_chords[ch_i][i];
                if (note_f > 120.0f) note_f = 120.0f;
                float det_mul = 1.0f + ((float)(i - 1.5f) * detn);
                v->phase[i] += md16_midi_hz_f(note_f) * det_mul * inv_sr;
                if (v->phase[i] >= 1.0f) v->phase[i] -= 1.0f;
                /* Band-limited-ish dual saw/pulse blend */
                float saw = 2.0f * v->phase[i] - 1.0f;
                float sq  = (v->phase[i] < 0.5f) ? 0.5f : -0.5f;
                sum += (0.72f * saw + 0.28f * sq) * 0.25f;
            }
            SvfState lp_st = { v->z1, v->z2 };
            float lp = 0.0f;
            float g = md16_clampf((cut * (0.35f + 0.95f * v->aux_env)) * inv_sr * MD16_PI, 0.012f, 1.05f);
            svf_process(&lp_st, sum, g, 0.65f, &lp, NULL, NULL);
            v->z1 = lp_st.ic1eq; v->z2 = lp_st.ic2eq;
            out = tanh_fast(lp * 1.45f) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9972f;
            break;
        }
        case M_EFM_XT: {
            /* MDX X.11 Extended FM Tom / Melodic FM (pitch env + harmonic ratio + feedback) */
            float f0   = md16_midi_hz_f(p0f);
            float dec  = decay_coeff_ms(40.0f + (float)p1 * (float)p1 * 0.280f);
            float idx  = (float)p2 * (30.0f / 127.0f);
            float swp  = (float)p2 * (2.6f / 127.0f);
            float rat  = 0.5f + (float)(p3 & 0x3FU) * (5.5f / 63.0f);
            float fb   = (p3 >= 64U) ? ((float)(p3 - 64U) * (1.8f / 63.0f)) : 0.12f;
            float fc   = f0 * (1.0f + swp * v->aux_env * v->aux_env);
            v->phase[0] += fc * inv_sr;
            v->phase[1] += (fc * rat) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float m_out = sin_fast(v->phase[1] + fb * v->z1);
            v->z1 = m_out;
            out = tanh_fast(sin_fast(v->phase[0] + idx * v->aux_env * m_out * 0.16f) * 1.25f) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9968f;
            break;
        }
        case M_BCTR: {
            /* MDX X.11 Bit-Crushed / Ring-Mod Digital Glitch Percussion */
            float f0   = param_exp_map_f(p0f, 40.0f, 3200.0f);
            float dec  = decay_coeff_ms(15.0f + (float)p1 * (float)p1 * 0.175f);
            float ring = (float)p2 * (1.0f / 127.0f);
            uint32_t hold = 1U + ((uint32_t)p3 * (uint32_t)p3 * 48U) / (127U * 127U);
            v->phase[0] += (f0 * (1.0f + 1.8f * v->aux_env)) * inv_sr;
            v->phase[1] += (f0 * (1.37f + ring * 4.2f)) * inv_sr;
            if (v->phase[0] >= 1.0f) v->phase[0] -= 1.0f;
            if (v->phase[1] >= 1.0f) v->phase[1] -= 1.0f;
            float c = sin_fast(v->phase[0]);
            float m = (v->phase[1] < 0.5f) ? 1.0f : -1.0f;
            float sig = c * (1.0f - ring) + (c * m) * ring;
            if ((v->age_samples % hold) == 0U) {
                /* 4-bit to 7-bit XOR digital fold */
                int32_t q = (int32_t)(sig * 15.0f);
                if (p3 > 64U) q ^= (int32_t)((p3 - 64U) >> 3);
                v->z3 = md16_clampf((float)q * (1.0f / 15.0f), -1.0f, 1.0f);
            }
            out = tanh_fast(v->z3 * 1.35f) * v->amp_env;
            v->amp_env *= dec;
            v->aux_env *= 0.9955f;
            break;
        }

        default:
            v->active = 0U;
            return 0.0f;
    }

    v->age_samples++;
    if (v->active == 2U) {
        /* 2 ms anti-click exponential choke fade */
        out *= v->choke_gain;
        v->choke_gain *= 0.94f;
        if (v->choke_gain < 0.001f) v->active = 0U;
    } else if (v->amp_env < 0.0005f && v->machine_id != M_GND_IMP) {
        v->active = 0U;
    }

    return out * ((float)v->vel_gain_q7 * (1.0f / 127.0f));
}
