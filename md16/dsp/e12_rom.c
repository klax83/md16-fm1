/**
 * @file e12_rom.c
 * @brief Procedural 8-bit u-law E12 drum ROM bank + 1 KB O(1) decode LUT.
 *
 * Generates 14 punchy 12-bit-style classic percussion hits (BD, SD, HT, LT, CP,
 * RS, CB, CH, OH, RC, CC, SH, TR, CL) at init so the repository remains 100%
 * self-contained without binary blobs. On AC791N hardware builds, these tables
 * can be pre-baked into const Flash ROM (.rodata).
 */
#include "e12_rom.h"
#include "dsp_math.h"
#include "../hal/fm1_hal.h"

static MD16_CACHE_RAM float   g_ulaw_lut[256];
static MD16_CACHE_RAM uint8_t g_e12_bank[MD16_E12_COUNT][MD16_E12_SAMPLE_LEN];
static int                    g_e12_ready = 0;

static const char *const g_e12_names[MD16_E12_COUNT] = {
    "E12-BD", "E12-SD", "E12-HT", "E12-LT", "E12-CP", "E12-RS", "E12-CB",
    "E12-CH", "E12-OH", "E12-RC", "E12-CC", "E12-SH", "E12-TR", "E12-CL"
};

static E12Sample g_e12_desc[MD16_E12_COUNT];

void e12_rom_init(void) {
    if (g_e12_ready) return;

    for (uint32_t i = 0; i < 256U; ++i) {
        g_ulaw_lut[i] = ulaw_decode((uint8_t)i);
    }

    uint32_t rng = 0x12E12E12U;
    for (uint32_t id = 0; id < MD16_E12_COUNT; ++id) {
        float phase = 0.0f;
        float phase2 = 0.0f;
        for (uint32_t n = 0; n < MD16_E12_SAMPLE_LEN; ++n) {
            float t = (float)n / (float)MD16_HALF_SAMPLE_RATE;
            float env = exp_fast(-t * (18.0f + (float)(id % 4) * 10.0f));
            float s = 0.0f;
            float nz = noise_white(&rng);

            switch (id) {
                case 0: /* E12-BD: punchy Linndrum/SP kick */
                    phase += (52.0f + 160.0f * exp_fast(-t * 65.0f)) / (float)MD16_HALF_SAMPLE_RATE;
                    s = tanh_fast((sin_fast(phase) + 0.35f * nz * exp_fast(-t * 180.0f)) * 1.6f) * exp_fast(-t * 14.0f);
                    break;
                case 1: /* E12-SD: crunchy 12-bit snare */
                    phase += 195.0f / (float)MD16_HALF_SAMPLE_RATE;
                    s = (0.55f * sin_fast(phase) * exp_fast(-t * 32.0f) + 0.75f * nz * exp_fast(-t * 22.0f));
                    break;
                case 2: /* E12-HT */
                case 3: /* E12-LT */ {
                    float f0 = (id == 2) ? 210.0f : 115.0f;
                    phase += (f0 + f0 * 0.7f * exp_fast(-t * 40.0f)) / (float)MD16_HALF_SAMPLE_RATE;
                    s = tanh_fast(sin_fast(phase) * 1.4f) * exp_fast(-t * 16.0f);
                    break;
                }
                case 4: /* E12-CP: crisp multi-burst clap */ {
                    float burst = (n < 700U && ((n % 190U) < 75U)) ? 1.0f : 0.45f * exp_fast(-t * 18.0f);
                    s = nz * burst;
                    break;
                }
                case 5: /* E12-RS: woody rimshot */
                    phase  += 480.0f / (float)MD16_HALF_SAMPLE_RATE;
                    phase2 += 1740.0f / (float)MD16_HALF_SAMPLE_RATE;
                    s = tanh_fast((sin_fast(phase) + 0.7f * sin_fast(phase2)) * 2.0f) * exp_fast(-t * 55.0f);
                    break;
                case 6: /* E12-CB: metallic cowbell */
                    phase  += 545.0f / (float)MD16_HALF_SAMPLE_RATE;
                    phase2 += 812.0f / (float)MD16_HALF_SAMPLE_RATE;
                    s = ((sin_fast(phase) > 0.0f ? 0.5f : -0.5f) + (sin_fast(phase2) > 0.0f ? 0.5f : -0.5f)) * exp_fast(-t * 20.0f);
                    break;
                case 7: /* E12-CH */
                case 8: /* E12-OH */ {
                    float dec = (id == 7) ? 55.0f : 12.0f;
                    phase  += 3120.0f / (float)MD16_HALF_SAMPLE_RATE;
                    phase2 += 4870.0f / (float)MD16_HALF_SAMPLE_RATE;
                    s = (0.5f * nz + 0.5f * sin_fast(phase + 2.5f * sin_fast(phase2))) * exp_fast(-t * dec);
                    break;
                }
                default: /* RC, CC, SH, TR, CL */
                    phase  += (800.0f + (float)id * 230.0f) / (float)MD16_HALF_SAMPLE_RATE;
                    phase2 += (1370.0f + (float)id * 310.0f) / (float)MD16_HALF_SAMPLE_RATE;
                    s = (0.4f * nz + 0.6f * sin_fast(phase + 1.8f * sin_fast(phase2))) * env;
                    break;
            }
            g_e12_bank[id][n] = ulaw_encode(s);
        }
        g_e12_desc[id].name   = g_e12_names[id];
        g_e12_desc[id].data   = g_e12_bank[id];
        g_e12_desc[id].length = MD16_E12_SAMPLE_LEN;
    }

    g_e12_ready = 1;
}

/* Boot-initialized by e12_rom_init() before audio starts; zero Flash callees here */
MD16_AT_RAM const E12Sample *e12_rom_get(uint8_t index) {
    return &g_e12_desc[index % MD16_E12_COUNT];
}

MD16_AT_RAM float e12_ulaw_lut(uint8_t code) {
    return g_ulaw_lut[code];
}
