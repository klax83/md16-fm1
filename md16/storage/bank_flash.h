/**
 * @file bank_flash.h
 * @brief 36 KB A/B ping-pong wear-leveled Flash bank layout (Puya & UC25HQ80 safe).
 */
#ifndef MD16_BANK_FLASH_H
#define MD16_BANK_FLASH_H

#include <stdint.h>
#include <stdbool.h>
#include "../seq/seq_types.h"
#include "../seq/sequencer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MD16_FLASH_MAGIC   0x3631444DU /* "MD16" */
#define MD16_FLASH_VERSION 0x0104U     /* v3 clean blank patterns + 8 Factory Kits */

typedef struct __attribute__((aligned(4))) {
    uint32_t magic;
    uint16_t version;
    uint16_t bank_id;       /* 0..3 (Banks A..D) */
    uint32_t generation;    /* Monotonic write counter for A/B slot arbitration */
    uint16_t plock_count;   /* Serialized 4-byte PLock records following bitmap */
    uint16_t flags;
    uint32_t payload_crc32; /* IEEE CRC32 over Kits + Patterns + Song + Bitmap + PLocks */
} FlashBankHeader;

typedef struct __attribute__((aligned(4))) {
    uint16_t key;
    uint8_t  param_id;
    uint8_t  value;
} FlashPLockRecord;

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(FlashBankHeader)  == 20, "FlashBankHeader must be 20 bytes");
_Static_assert(sizeof(FlashPLockRecord) == 4,  "FlashPLockRecord must be 4 bytes");
#endif

uint32_t md16_crc32(const void *data, size_t len);

bool bank_flash_save(uint8_t bank_id, const Kit kits[16],
                     const Pattern patterns[16], const SongRow song_rows[64],
                     uint8_t song_row_count, const PLockStore *pl,
                     ParamSPSC *pq, volatile uint8_t *core1_xip_ack);

bool bank_flash_load(uint8_t bank_id, Kit kits[16],
                     Pattern patterns[16], SongRow song_rows[64],
                     uint8_t *out_song_row_count, PLockStore *pl);

#ifdef __cplusplus
}
#endif

#endif /* MD16_BANK_FLASH_H */
