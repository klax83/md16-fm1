/**
 * @file dsp_math.h
 * @brief Fast zero-stdlib-call audio DSP math primitives for AC791N pi32v2 FPU & WASM.
 *
 * Avoids heavy <math.h> transcendentals (sinf, tanhf, expf) inside per-sample loops.
 */
#ifndef MD16_DSP_MATH_H
#define MD16_DSP_MATH_H

#include <stdint.h>
#include "dsp_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MD16_PI
#define MD16_PI 3.14159265358979323846f
#endif

/* Zero-libm inline fabsf/floorf (safe inside .volatile_ram_code during Flash erase) */
static inline float md16_fabsf(float x) {
    return (x < 0.0f) ? -x : x;
}

static inline float md16_floorf(float v) {
    int32_t i = (int32_t)v;
    return (v < (float)i) ? (float)(i - 1) : (float)i;
}

static inline float md16_clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline uint8_t md16_clamp_u7(int32_t v) {
    return (uint8_t)(v < 0 ? 0 : (v > 127 ? 127 : v));
}

/* Normalized phase p in [0, 1). Bhaskara-style parabolic sine (max error < 0.001). */
static inline float sin_fast(float p) {
    p -= (float)((int32_t)p);
    if (p < 0.0f) p += 1.0f;
    float x = p - 0.5f;
    float y = x * (1.0f - md16_fabsf(x) * 2.0f);
    return y * (3.10f + 7.20f * md16_fabsf(y)) * -2.0f;
}

/* Smooth rational Pade tanh approximation. */
static inline float tanh_fast(float x) {
    if (x > 3.0f)  return  1.0f;
    if (x < -3.0f) return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/* Zero-libm fast exp(x) for decay envelopes (x <= 0). */
static inline float exp_fast(float x) {
    if (x >= 0.0f) return 1.0f;
    if (x < -20.0f) return 0.0f;
    float u = -x * 0.125f;
    float d = 1.0f + u * (1.0f + u * (0.5f + u * (0.16666667f + u * 0.04166667f)));
    float r = 1.0f / d;
    r *= r;
    r *= r;
    r *= r;
    return r;
}

/* Fast per-voice xorshift32 white noise in [-1, 1]. */
static inline float noise_white(uint32_t *s) {
    uint32_t x = *s;
    if (x == 0U) x = 0x9E3779B9U;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return (float)((int32_t)x) * 4.65661287e-10f;
}

/* Continuous floating-point exponential mapping for 0..127 parameter into [fmin, fmax]. */
static inline float param_exp_map_f(float val, float fmin, float fmax) {
    float t = val * (1.0f / 127.0f);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float curve = t * t * (0.35f + 0.65f * t);
    return fmin + (fmax - fmin) * curve;
}

/* Exponential mapping for 0..127 MIDI parameter into [fmin, fmax]. */
static inline float param_exp_map(uint8_t val, float fmin, float fmax) {
    return param_exp_map_f((float)val, fmin, fmax);
}

/* Compute per-sample exponential decay multiplier from decay_ms at 44.1 kHz. */
static inline float decay_coeff_ms(float ms) {
    if (ms < 1.0f) ms = 1.0f;
    /* -60 dB (0.001) in ms: exp(-6.907755 / (ms * 44.1)) ~= 1 - 6.907755 / N */
    float n = ms * (MD16_SAMPLE_RATE * 0.001f);
    float a = 1.0f - (6.907755f / n);
    return a < 0.0f ? 0.0f : (a > 0.99995f ? 0.99995f : a);
}

/* TPT Cytomic State Variable Filter step (returns LP, BP, HP simultaneously). */
static inline void svf_process(SvfState *st, float v0, float g, float k,
                               float *lp, float *bp, float *hp) {
    float a1 = 1.0f / (1.0f + g * (g + k));
    float a2 = g * a1;
    float a3 = g * a2;
    float v3 = v0 - st->ic2eq;
    float v1 = a1 * st->ic1eq + a2 * v3;
    float v2 = st->ic2eq + a2 * st->ic1eq + a3 * v3;
    st->ic1eq = 2.0f * v1 - st->ic1eq;
    st->ic2eq = 2.0f * v2 - st->ic2eq;
    if (lp) *lp = v2;
    if (bp) *bp = v1;
    if (hp) *hp = v0 - k * v1 - v2;
}

/* Fast G.711-style 8-bit u-law encode/decode for E12 ROM & UW loopback buffer. */
static inline uint8_t ulaw_encode(float sample) {
    float x = md16_clampf(sample, -1.0f, 1.0f);
    int sign = (x < 0.0f) ? 0x80 : 0x00;
    float mag = md16_fabsf(x);
    /* u=255 companding curve: log(1 + 255*mag) / log(256) approximated cleanly */
    int pcm = (int)(mag * 32635.0f) + 132;
    if (pcm > 32767) pcm = 32767;
    int exp = 7;
    for (int mask = 0x4000; (pcm & mask) == 0 && exp > 0; mask >>= 1) {
        exp--;
    }
    int mant = (pcm >> (exp + 3)) & 0x0F;
    return (uint8_t)(~(sign | (exp << 4) | mant));
}

static inline float ulaw_decode(uint8_t u) {
    uint8_t c = (uint8_t)(~u);
    int sign = c & 0x80;
    int exp  = (c >> 4) & 0x07;
    int mant = c & 0x0F;
    int t = ((mant << 3) + 0x84) << exp;
    t -= 0x84;
    float v = (float)(sign ? -t : t) * (1.0f / 32768.0f);
    return v;
}

#ifdef __cplusplus
}
#endif

#endif /* MD16_DSP_MATH_H */
