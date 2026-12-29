/**
 * @file e12_rom.h
 * @brief 14 classic crunchy 8-bit u-law E12 drum transients (O(1) offset & reverse).
 */
#ifndef MD16_E12_ROM_H
#define MD16_E12_ROM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MD16_E12_COUNT       14U
#define MD16_E12_SAMPLE_LEN  1536U /* ~70 ms @ 22.05 kHz crunchy transient per hit (21 KB in cache_ram) */

typedef struct {
    const char    *name;   /* Control/UI context ONLY (Flash .rodata; never deref in audio ISR) */
    const uint8_t *data;
    uint32_t       length;
} E12Sample;

void             e12_rom_init(void);
const E12Sample *e12_rom_get(uint8_t index);
float            e12_ulaw_lut(uint8_t code);

#ifdef __cplusplus
}
#endif

#endif /* MD16_E12_ROM_H */
