/**
 * @file dsp_fx.c
 * @brief Per-track FX chain + Master Bus (RHYTHM ECHO, RBOX Gatebox Reverb, DYNAMIX).
 */
#include "dsp_fx.h"
#include "dsp_math.h"
#include <string.h>

/* Mutually prime 22.05 kHz lengths for RBOX Gatebox Reverb (total = 3,002 samples) */
MD16_AUDIO_DATA static const uint32_t g_rbox_len[6] = { 557U, 641U, 709U, 809U, 113U, 173U };
MD16_AUDIO_DATA static const uint32_t g_rbox_off[6] = { 0U, 557U, 1198U, 1907U, 2716U, 2829U };

void dsp_fx_init(MasterFXState *mfx) {
    memset(mfx, 0, sizeof(*mfx));
    mfx->dither_rng = 0xD174E801U;
}

MD16_AT_RAM void dsp_track_fx_sample(TrackDSP *v, float in,
                                     float *mix_l, float *mix_r,
                                     float *echo_l, float *echo_r,
                                     float *rbox_in) {
    float x = in;

    /* 1. DIST (Overdrive: clean at 0 -> brutal 48x industrial saturation at 127) */
    uint8_t dist = v->eff_params[4];
    if (dist > 0U) {
        float d = (float)dist * (1.0f / 127.0f);
        float drive = 1.0f + d * d * 47.0f;
        x = tanh_fast(x * drive) / (1.0f + d * 0.45f);
    }

    /* 2. DECIM (Coupled Sample-Rate & Bit-Depth Reduction: up to 64x crush) */
    uint8_t decim = v->eff_params[5];
    if (decim > 0U) {
        float d = (float)decim * (1.0f / 127.0f);
        float step = 1.0f + d * d * 63.0f;
        v->fx.phase_acc += 1.0f;
        if (v->fx.phase_acc >= step) {
            v->fx.phase_acc -= step;
            float levels = (float)(1U << (16U - ((uint32_t)decim * 13U) / 127U));
            float vq = md16_clampf(x * levels + 0.5f, -1e8f, 1e8f);
            v->fx.hold_sample = md16_floorf(vq) / levels;
        }
        x = v->fx.hold_sample;
    }

    /* 3. AM (Ring Modulation) */
    uint8_t am_d = (uint8_t)(v->eff_params[11] >> 3); /* 0..15 */
    if (am_d > 0U) {
        uint8_t am_f = v->am_depth_freq & 0x0FU;
        float freq = 20.0f + (float)(am_f * am_f) * 17.5f;
        v->fx.am_phase += freq * (1.0f / (float)MD16_SAMPLE_RATE);
        if (v->fx.am_phase >= 1.0f) v->fx.am_phase -= 1.0f;
        float depth = (float)am_d * (1.0f / 15.0f);
        x *= (1.0f - depth + depth * sin_fast(v->fx.am_phase));
    }

    /* 4. 1-Band Parametric Peaking EQ (bypassed only at neutral eq_g == 8) */
    uint8_t eq_g = v->eq_freq_gain & 0x0FU;
    if (eq_g != 8U) {
        uint8_t eq_f = (v->eq_freq_gain >> 4) & 0x0FU;
        float freq = param_exp_map((uint8_t)(eq_f << 3), 80.0f, 10000.0f);
        float g = md16_clampf(freq * (MD16_PI / (float)MD16_SAMPLE_RATE), 0.01f, 0.9f);
        float bp = 0.0f;
        svf_process(&v->fx.eq_svf, x, g, 0.7f, NULL, &bp, NULL);
        /* Asymmetric scaling prevents SVF BP peak (1/0.7) from phase-inverting cuts */
        float gain = (eq_g > 8U) ? ((float)(eq_g - 8U) * 0.32f)
                                 : ((float)((int)eq_g - 8) * 0.085f);
        x += bp * gain;
    }

    /* 5. Bipolar TPT SVF Filter (FLTF 0..61=LP, 62..66=Bypass, 67..127=HP, Q up to 24) */
    uint8_t fltf = v->eff_params[6];
    if (fltf < 62U || fltf > 66U) {
        float q_norm = (float)v->eff_params[10] * (1.0f / 127.0f);
        float q = 0.7f + q_norm * q_norm * 23.3f;
        float k = 1.0f / q;
        float lp = 0.0f, hp = 0.0f;
        if (fltf < 62U) {
            float cut = param_exp_map((uint8_t)((fltf * 127U) / 61U), 40.0f, 17000.0f);
            float g = md16_clampf(cut * (MD16_PI / (float)MD16_SAMPLE_RATE), 0.004f, 1.15f);
            svf_process(&v->fx.svf, x, g, k, &lp, NULL, &hp);
            x = lp;
        } else {
            float cut = param_exp_map((uint8_t)(((fltf - 67U) * 127U) / 60U), 40.0f, 13000.0f);
            float g = md16_clampf(cut * (MD16_PI / (float)MD16_SAMPLE_RATE), 0.004f, 1.05f);
            svf_process(&v->fx.svf, x, g, k, &lp, NULL, &hp);
            x = hp;
        }
    }

    /* 6. VOL / Equal-Power Pan + ECHO/RBOX Send Split */
    float target_vol  = (float)v->eff_params[8] * (1.0f / 127.0f);
    float target_send = (float)v->eff_params[7] * (1.0f / 127.0f);
    v->fx.smooth_vol  += 0.05f * (target_vol - v->fx.smooth_vol);
    v->fx.smooth_send += 0.05f * (target_send - v->fx.smooth_send);

    float p = (float)v->eff_params[9] * (1.0f / 127.0f); /* 0=L, 0.5=C, 1=R */
    float gl = (1.0f - p) * 1.414f;
    float gr = p * 1.414f;
    float dry = x * v->fx.smooth_vol;

    *mix_l += dry * gl;
    *mix_r += dry * gr;

    if (v->fx.smooth_send > 0.001f) {
        float s = dry * v->fx.smooth_send;
        float rbox_ratio = (float)(v->send_split & 0x0FU) * (1.0f / 15.0f);
        float echo_ratio = 1.0f - rbox_ratio;
        *echo_l  += s * gl * echo_ratio;
        *echo_r  += s * gr * echo_ratio;
        *rbox_in += s * rbox_ratio;
    }
}

MD16_AT_RAM void dsp_master_process_block(MasterFXState *mfx, const MasterConfig *cfg,
                                          MachineSharedMem *shared,
                                          const float *mix_l, const float *mix_r,
                                          const float *echo_l, const float *echo_r,
                                          const float *rbox_in,
                                          int16_t *out_interleaved_stereo) {
    /* Pre-compute Master Bus parameters once per 64-sample block */
    uint32_t echo_delay = 140U + ((uint32_t)cfg->echo_time * (MD16_ECHO_FRAMES - 160U)) / 127U;
    float echo_fb   = (float)cfg->echo_fb * (1.35f / 127.0f);
    float echo_filt = 0.05f + (float)cfg->echo_filt * (0.92f / 127.0f);
    float echo_lvl  = (float)cfg->echo_lvl * (1.35f / 127.0f);

    float rbox_dec  = 0.50f + (float)cfg->rbox_dec * (0.475f / 127.0f);
    float rbox_damp = 0.10f + (float)cfg->rbox_damp * (0.85f / 127.0f);
    float rbox_gate = (float)cfg->rbox_gate * (0.24f / 127.0f);
    float rbox_lev  = (float)cfg->rbox_lev * (1.35f / 127.0f);

    float lo_gain = ((float)cfg->dyn_lo - 64.0f) * (0.022f);
    float hi_gain = ((float)cfg->dyn_hi - 64.0f) * (0.022f);
    float thresh  = 0.10f + (float)(127U - cfg->dyn_thresh) * (0.90f / 127.0f);
    float ratio   = 1.0f + (float)cfg->dyn_ratio * (15.0f / 127.0f);
    float makeup  = 0.85f + (float)cfg->dyn_makeup * (2.15f / 127.0f);

    for (uint32_t n = 0; n < MD16_BLOCK_SIZE; ++n) {
        float l = mix_l[n];
        float r = mix_r[n];

        /* 22.05 kHz half-rate RHYTHM ECHO + RBOX Gatebox Reverb (2-tap box average) */
        mfx->half_phase ^= 1U;
        if (mfx->half_phase == 1U) {
            mfx->echo_decim_l = echo_l[n];
            mfx->echo_decim_r = echo_r[n];
            mfx->rbox_decim   = rbox_in[n];
        } else {
            float el_in = 0.5f * (mfx->echo_decim_l + echo_l[n]);
            float er_in = 0.5f * (mfx->echo_decim_r + echo_r[n]);
            float rin   = 0.5f * (mfx->rbox_decim   + rbox_in[n]);

            /* --- RHYTHM ECHO (Stereo Ping-Pong) --- */
            if (cfg->echo_lvl > 0U || cfg->echo_fb > 0U) {
                uint32_t rd = (mfx->echo_wr + MD16_ECHO_FRAMES - echo_delay) % MD16_ECHO_FRAMES;
                float dl = (float)mfx->echo_buf[rd][0] * (1.0f / 32768.0f);
                float dr = (float)mfx->echo_buf[rd][1] * (1.0f / 32768.0f);
                mfx->echo_lp_l += echo_filt * (dl - mfx->echo_lp_l);
                mfx->echo_lp_r += echo_filt * (dr - mfx->echo_lp_r);
                float wl = tanh_fast(el_in + echo_fb * mfx->echo_lp_r);
                float wr = tanh_fast(er_in + echo_fb * mfx->echo_lp_l);
                mfx->echo_buf[mfx->echo_wr][0] = (int16_t)(wl * 32760.0f);
                mfx->echo_buf[mfx->echo_wr][1] = (int16_t)(wr * 32760.0f);
                mfx->echo_wr = (mfx->echo_wr + 1U) % MD16_ECHO_FRAMES;
                mfx->last_el = mfx->echo_lp_l;
                mfx->last_er = mfx->echo_lp_r;
            } else {
                mfx->last_el = 0.0f;
                mfx->last_er = 0.0f;
            }

            /* --- RBOX Gatebox Reverb (4 Prime Combs + 2 Prime Allpasses + Smooth Gate) --- */
            if (cfg->rbox_lev > 0U) {
                float csum_l = 0.0f, csum_r = 0.0f;
                for (int c = 0; c < 4; ++c) {
                    uint32_t idx = g_rbox_off[c] + mfx->rbox_wr[c];
                    float y = (float)mfx->rbox_buf[idx] * (1.0f / 32768.0f);
                    mfx->rbox_lp[c] += rbox_damp * (y - mfx->rbox_lp[c]);
                    float fb_val = rin + mfx->rbox_lp[c] * rbox_dec;
                    float shaped = md16_clampf(fb_val + mfx->rbox_err[c], -0.999f, 0.999f);
                    int16_t q = (int16_t)(shaped * 32760.0f);
                    mfx->rbox_err[c] = shaped - ((float)q * (1.0f / 32760.0f));
                    mfx->rbox_buf[idx] = q;
                    mfx->rbox_wr[c] = (mfx->rbox_wr[c] + 1U) % g_rbox_len[c];
                    if (c & 1) csum_r += y; else csum_l += y;
                }
                float rev = (csum_l + csum_r) * 0.25f;
                for (int a = 4; a < 6; ++a) {
                    uint32_t idx = g_rbox_off[a] + mfx->rbox_wr[a];
                    float buf_out = (float)mfx->rbox_buf[idx] * (1.0f / 32768.0f);
                    float ap_in   = rev + buf_out * 0.5f;
                    float ap_out  = buf_out - ap_in * 0.5f;
                    mfx->rbox_buf[idx] = (int16_t)(md16_clampf(ap_in, -0.999f, 0.999f) * 32760.0f);
                    mfx->rbox_wr[a] = (mfx->rbox_wr[a] + 1U) % g_rbox_len[a];
                    rev = ap_out;
                }
                float abs_r = md16_fabsf(rev);
                mfx->rbox_gate_env += ((abs_r > mfx->rbox_gate_env) ? 0.15f : 0.004f) * (abs_r - mfx->rbox_gate_env);
                float target_g = (rbox_gate <= 0.002f || mfx->rbox_gate_env >= rbox_gate) ? 1.0f : 0.0f;
                mfx->rbox_gate_gain += 0.08f * (target_g - mfx->rbox_gate_gain);
                mfx->last_rl = (rev + (csum_l - csum_r) * 0.12f) * mfx->rbox_gate_gain;
                mfx->last_rr = (rev - (csum_l - csum_r) * 0.12f) * mfx->rbox_gate_gain;
            } else {
                mfx->last_rl = 0.0f;
                mfx->last_rr = 0.0f;
            }
        }

        l += mfx->last_el * echo_lvl + mfx->last_rl * rbox_lev;
        r += mfx->last_er * echo_lvl + mfx->last_rr * rbox_lev;

        /* --- DYNAMIX 2-Band Tilt/Shelf EQ --- */
        mfx->lo_l += 0.013f * (l - mfx->lo_l);
        mfx->lo_r += 0.013f * (r - mfx->lo_r);
        mfx->hi_l += 0.55f  * (l - mfx->hi_l);
        mfx->hi_r += 0.55f  * (r - mfx->hi_r);
        l += mfx->lo_l * lo_gain + (l - mfx->hi_l) * hi_gain;
        r += mfx->lo_r * lo_gain + (r - mfx->hi_r) * hi_gain;

        /* --- DYNAMIX Linked Stereo Compressor --- */
        float al = md16_fabsf(l);
        float ar = md16_fabsf(r);
        float peak = al > ar ? al : ar;
        float coeff = (peak > mfx->comp_env) ? 0.015f : 0.00028f; /* 1.5ms atk, 80ms rel */
        mfx->comp_env += coeff * (peak - mfx->comp_env);
        float gain = makeup;
        if (mfx->comp_env > thresh && mfx->comp_env > 0.0001f) {
            float over = mfx->comp_env / thresh;
            float comp = 1.0f / (1.0f + (over - 1.0f) * (1.0f - 1.0f / ratio));
            gain *= comp;
        }
        l *= gain;
        r *= gain;

        /* --- UW Internal Master-Bus Capture (when src_ext == 0) --- */
        if (shared->uw_rec.active && !shared->uw_rec.src_ext) {
            float mono = 0.5f * (l + r);
            /* 2-pole Butterworth-like LPF (~9 kHz @ 44.1 kHz) prevents 11-22 kHz alias fold */
            shared->uw_rec.lpf_z1 += 0.62f * (mono - shared->uw_rec.lpf_z1);
            shared->uw_rec.lpf_z2 += 0.62f * (shared->uw_rec.lpf_z1 - shared->uw_rec.lpf_z2);
            if (mfx->half_phase == 0U) {
                uint32_t wp = shared->uw_rec.write_pos;
                if (wp < shared->uw_rec.len_samples && wp < MD16_UW_BUF_LEN) {
                    shared->uw_buf[wp] = ulaw_encode(tanh_fast(shared->uw_rec.lpf_z2));
                    shared->uw_rec.write_pos = wp + 1U;
                    shared->uw_rec.valid_len = wp + 1U;
                } else {
                    shared->uw_rec.active = 0U;
                }
            }
        }

        /* --- Final Soft-Clipper + TPDF Dither -> int16 Stereo DMA --- */
        float cl = tanh_fast(l * 0.92f) * 32760.0f;
        float cr = tanh_fast(r * 0.92f) * 32760.0f;
        float d1 = noise_white(&mfx->dither_rng) * 0.5f;
        float d2 = noise_white(&mfx->dither_rng) * 0.5f;
        out_interleaved_stereo[n * 2U + 0U] = (int16_t)md16_clampf(cl + d1 + d2, -32767.0f, 32767.0f);
        out_interleaved_stereo[n * 2U + 1U] = (int16_t)md16_clampf(cr + d1 - d2, -32767.0f, 32767.0f);
    }
}
