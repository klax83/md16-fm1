/**
 * @file bank_flash.c
 * @brief 36 KB A/B ping-pong wear-leveled Flash bank persistence + CRC32 + XIP guard.
 *
 * Guarantees power-loss / brownout safety on both Puya and Autumn 2026+ UC25HQ80
 * (0xB36014) 1 MB SPI Flash chips: never erases the active valid slot until the
 * alternate slot passes full IEEE CRC32 read-back verification.
 */
#include "bank_flash.h"
#include "../hal/fm1_hal.h"
#include "../dsp/dsp_engine.h"
#include "../seq/plock.h"
#include <stdlib.h>
#include <string.h>

static bool probe_slot(uint8_t *buf, uint8_t bank_id, uint8_t slot_ab, FlashBankHeader *out_hdr);

uint32_t md16_crc32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static uint32_t slot_offset(uint8_t bank_id, uint8_t slot_ab) {
    return ((uint32_t)(bank_id & 3U) * 2U + (uint32_t)(slot_ab & 1U)) * MD16_FLASH_BANK_BYTES;
}

static bool slot_in_bounds(uint8_t bank_id, uint8_t slot_ab) {
    uint32_t sz  = fm1_hal_flash_size();
    uint32_t off = slot_offset(bank_id, slot_ab);
    return (sz >= MD16_FLASH_BANK_BYTES) && (off <= sz - MD16_FLASH_BANK_BYTES);
}

static bool probe_slot(uint8_t *buf, uint8_t bank_id, uint8_t slot_ab, FlashBankHeader *out_hdr) {
    if (!buf || !slot_in_bounds(bank_id, slot_ab)) return false;
    uint32_t off = slot_offset(bank_id, slot_ab);
    if (!fm1_hal_flash_read(off, buf, MD16_FLASH_BANK_BYTES)) return false;

    FlashBankHeader hdr;
    memcpy(&hdr, buf, sizeof(hdr));
    if (hdr.magic != MD16_FLASH_MAGIC || hdr.version != MD16_FLASH_VERSION) return false;
    if (hdr.bank_id != bank_id || hdr.plock_count > PLOCK_POOL_SIZE) return false;

    size_t payload_len = (16U * sizeof(Kit)) + (16U * sizeof(Pattern)) +
                         (64U * sizeof(SongRow)) + sizeof(((PLockStore *)0)->step_bitmap) +
                         ((size_t)hdr.plock_count * sizeof(FlashPLockRecord));
    if (sizeof(FlashBankHeader) + payload_len > MD16_FLASH_BANK_BYTES) return false;

    uint32_t calc = md16_crc32(buf + sizeof(FlashBankHeader), payload_len);
    if (calc != hdr.payload_crc32) return false;

    if (out_hdr) *out_hdr = hdr;
    return true;
}

bool bank_flash_save(uint8_t bank_id, const Kit kits[16],
                     const Pattern patterns[16], const SongRow song_rows[64],
                     uint8_t song_row_count, const PLockStore *pl,
                     ParamSPSC *pq, volatile uint8_t *core1_xip_ack) {
    if (bank_id >= MD16_FLASH_BANK_COUNT || !kits || !patterns || !song_rows || !pl) return false;

    uint8_t *buf = (uint8_t *)malloc(MD16_FLASH_BANK_BYTES);
    if (!buf) return false;

    /* 1. Determine current best slot & next A/B target */
    FlashBankHeader ha, hb;
    bool va = probe_slot(buf, bank_id, 0U, &ha);
    bool vb = probe_slot(buf, bank_id, 1U, &hb);

    uint8_t  target_slot = 0U;
    uint32_t next_gen    = 1U;
    if (va && vb) {
        if (ha.generation >= hb.generation) { target_slot = 1U; next_gen = ha.generation + 1U; }
        else                                { target_slot = 0U; next_gen = hb.generation + 1U; }
    } else if (va) {
        target_slot = 1U; next_gen = ha.generation + 1U;
    } else if (vb) {
        target_slot = 0U; next_gen = hb.generation + 1U;
    }
    if (!slot_in_bounds(bank_id, target_slot)) { free(buf); return false; }

    /* 2. Serialize payload into staging buffer (stripping PLockNode.next links) */
    memset(buf, 0xFF, MD16_FLASH_BANK_BYTES);
    uint8_t *w = buf + sizeof(FlashBankHeader);
    memcpy(w, kits,      16U * sizeof(Kit));                  w += 16U * sizeof(Kit);
    memcpy(w, patterns,  16U * sizeof(Pattern));              w += 16U * sizeof(Pattern);
    memcpy(w, song_rows, 64U * sizeof(SongRow));              w += 64U * sizeof(SongRow);
    memcpy(w, pl->step_bitmap, sizeof(pl->step_bitmap));      w += sizeof(pl->step_bitmap);

    uint16_t pl_cnt = 0U;
    for (uint32_t b = 0; b < PLOCK_BUCKET_COUNT; ++b) {
        uint16_t idx = pl->bucket_head[b];
        while (idx != PLOCK_NIL && pl_cnt < PLOCK_POOL_SIZE) {
            FlashPLockRecord rec;
            rec.key      = pl->pool[idx].key;
            rec.param_id = pl->pool[idx].param_id;
            rec.value    = pl->pool[idx].value;
            memcpy(w, &rec, sizeof(rec));
            w += sizeof(rec);
            pl_cnt++;
            idx = pl->pool[idx].next;
        }
    }

    size_t payload_len = (size_t)(w - (buf + sizeof(FlashBankHeader)));
    FlashBankHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic         = MD16_FLASH_MAGIC;
    hdr.version       = MD16_FLASH_VERSION;
    hdr.bank_id       = bank_id;
    hdr.generation    = next_gen;
    hdr.plock_count   = pl_cnt;
    hdr.flags         = (uint16_t)(song_row_count <= MD16_MAX_SONG_ROWS ? song_row_count : MD16_MAX_SONG_ROWS);
    hdr.payload_crc32 = md16_crc32(buf + sizeof(FlashBankHeader), payload_len);
    memcpy(buf, &hdr, sizeof(hdr));

    /* 3. Engage Core 1 XIP mute guard with bounded 20 ms timeout (no infinite deadlock) */
    if (pq) {
        ParamCmd mute = { CMD_XIP_MUTE, 0xFFU, 0U, 1U, 0U, 0U };
        uint32_t t0 = fm1_hal_millis();
        while (!dsp_spsc_push_cmd(pq, &mute)) {
            if ((uint32_t)(fm1_hal_millis() - t0) > 20U) break;
            MD16_MEM_BARRIER();
        }
#if !defined(FM1_HOST_TEST) && !defined(__EMSCRIPTEN__)
        if (core1_xip_ack) {
            t0 = fm1_hal_millis();
            while (!(*core1_xip_ack) && (uint32_t)(fm1_hal_millis() - t0) <= 20U) {
                fm1_hal_dcache_invalidate((void *)core1_xip_ack, sizeof(*core1_xip_ack));
                MD16_MEM_BARRIER();
            }
        }
#else
        (void)core1_xip_ack;
#endif
    }

    uint32_t base = slot_offset(bank_id, target_slot);
    bool ok = true;
    for (uint32_t s = 0; s < MD16_FLASH_BANK_SECTORS && ok; ++s) {
        ok = fm1_hal_flash_erase_sector(base + s * MD16_FLASH_SECTOR_BYTES);
    }
    size_t total_write = sizeof(FlashBankHeader) + payload_len;
    for (size_t off = 0; off < total_write && ok; off += 256U) {
        size_t chunk = (total_write - off > 256U) ? 256U : (total_write - off);
        ok = fm1_hal_flash_write_page(base + (uint32_t)off, buf + off, chunk);
    }

    /* 4. Release Core 1 XIP mute guard with bounded 20 ms timeout */
    if (pq) {
        ParamCmd unmute = { CMD_XIP_MUTE, 0xFFU, 0U, 0U, 0U, 0U };
        uint32_t t0 = fm1_hal_millis();
        while (!dsp_spsc_push_cmd(pq, &unmute)) {
            if ((uint32_t)(fm1_hal_millis() - t0) > 20U) break;
            MD16_MEM_BARRIER();
        }
#if !defined(FM1_HOST_TEST) && !defined(__EMSCRIPTEN__)
        if (core1_xip_ack) {
            t0 = fm1_hal_millis();
            while (*core1_xip_ack && (uint32_t)(fm1_hal_millis() - t0) <= 20U) {
                fm1_hal_dcache_invalidate((void *)core1_xip_ack, sizeof(*core1_xip_ack));
                MD16_MEM_BARRIER();
            }
        }
#endif
    }

    /* 5. Read-back CRC32 verification */
    FlashBankHeader verify_hdr;
    bool res = ok && probe_slot(buf, bank_id, target_slot, &verify_hdr) &&
               (verify_hdr.generation == next_gen);
    free(buf);
    return res;
}

bool bank_flash_load(uint8_t bank_id, Kit kits[16],
                     Pattern patterns[16], SongRow song_rows[64],
                     uint8_t *out_song_row_count, PLockStore *pl) {
    if (bank_id >= MD16_FLASH_BANK_COUNT || !kits || !patterns || !song_rows || !pl) return false;

    uint8_t *buf = (uint8_t *)malloc(MD16_FLASH_BANK_BYTES);
    if (!buf) return false;

    FlashBankHeader ha, hb;
    bool va = probe_slot(buf, bank_id, 0U, &ha);
    bool vb = probe_slot(buf, bank_id, 1U, &hb);
    if (!va && !vb) { free(buf); return false; }

    uint8_t best_slot = 0U;
    if (va && vb) best_slot = (hb.generation > ha.generation) ? 1U : 0U;
    else          best_slot = vb ? 1U : 0U;

    FlashBankHeader hdr;
    if (!probe_slot(buf, bank_id, best_slot, &hdr)) { free(buf); return false; }
    if (out_song_row_count) {
        uint8_t cnt = (uint8_t)(hdr.flags & 0xFFU);
        *out_song_row_count = (cnt <= MD16_MAX_SONG_ROWS) ? cnt : MD16_MAX_SONG_ROWS;
    }

    const uint8_t *r = buf + sizeof(FlashBankHeader);
    memcpy(kits,      r, 16U * sizeof(Kit));     r += 16U * sizeof(Kit);
    memcpy(patterns,  r, 16U * sizeof(Pattern)); r += 16U * sizeof(Pattern);
    memcpy(song_rows, r, 64U * sizeof(SongRow)); r += 64U * sizeof(SongRow);
    r += sizeof(pl->step_bitmap); /* Rebuilt cleanly by plock_set() */

    plock_init(pl);
    for (uint16_t i = 0; i < hdr.plock_count; ++i) {
        FlashPLockRecord rec;
        memcpy(&rec, r, sizeof(rec));
        r += sizeof(rec);
        uint8_t pat  = (uint8_t)((rec.key >> 10) & 0x0FU);
        uint8_t trk  = (uint8_t)((rec.key >> 6)  & 0x0FU);
        uint8_t step = (uint8_t)(rec.key & 0x3FU);
        plock_set(pl, pat, trk, step, rec.param_id, rec.value);
    }
    free(buf);
    return true;
}
