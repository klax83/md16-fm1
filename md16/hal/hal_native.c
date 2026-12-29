/**
 * @file hal_native.c
 * @brief Native host HAL implementation for unit tests, WAV rendering, and profiling.
 */
#include "fm1_hal.h"
#include <string.h>

static uint8_t g_mock_flash[MD16_FLASH_BANK_COUNT * 2U * MD16_FLASH_BANK_BYTES];

void fm1_hal_init(void) {
    memset(g_mock_flash, 0xFF, sizeof(g_mock_flash));
}

uint32_t fm1_hal_millis(void) {
    return 0U;
}

void fm1_hal_dcache_clean(const void *addr, size_t len) {
    (void)addr; (void)len;
}

void fm1_hal_dcache_invalidate(void *addr, size_t len) {
    (void)addr; (void)len;
}

uint32_t fm1_hal_flash_size(void) {
    return (uint32_t)sizeof(g_mock_flash);
}

bool fm1_hal_flash_read(uint32_t offset, void *dst, size_t len) {
    if (len > sizeof(g_mock_flash) || offset > sizeof(g_mock_flash) - len) return false;
    memcpy(dst, &g_mock_flash[offset], len);
    return true;
}

bool fm1_hal_flash_erase_sector(uint32_t offset) {
    uint32_t aligned = offset & ~(MD16_FLASH_SECTOR_BYTES - 1U);
    if (aligned >= sizeof(g_mock_flash)) return false;
    memset(&g_mock_flash[aligned], 0xFF, MD16_FLASH_SECTOR_BYTES);
    return true;
}

bool fm1_hal_flash_write_page(uint32_t offset, const void *src, size_t len) {
    if (len > sizeof(g_mock_flash) || offset > sizeof(g_mock_flash) - len) return false;
    memcpy(&g_mock_flash[offset], src, len);
    return true;
}

static uint32_t g_tft_blit_count = 0U;

void fm1_hal_tft_blit_strip(uint16_t y, uint16_t h, const uint16_t *rgb565) {
    (void)y; (void)h;
    if (rgb565) g_tft_blit_count++;
}

void fm1_hal_tft_blit_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *rgb565) {
    (void)x; (void)y; (void)w; (void)h;
    if (rgb565) g_tft_blit_count++;
}

uint32_t hal_native_tft_blits(void) {
    return g_tft_blit_count;
}

void hal_native_tft_reset(void) {
    g_tft_blit_count = 0U;
}

void hal_native_corrupt_flash_byte(uint32_t offset) {
    if (offset < sizeof(g_mock_flash)) {
        g_mock_flash[offset] ^= 0x5AU;
    }
}

static uint32_t g_midi_tx_count = 0U;
static uint8_t  g_midi_last[3]  = { 0U, 0U, 0U };

void fm1_hal_midi_send(uint8_t status, uint8_t d1, uint8_t d2) {
    g_midi_tx_count++;
    g_midi_last[0] = status;
    g_midi_last[1] = d1;
    g_midi_last[2] = d2;
}

uint32_t hal_native_midi_tx_count(void) {
    return g_midi_tx_count;
}

void hal_native_midi_reset(void) {
    g_midi_tx_count = 0U;
    g_midi_last[0] = g_midi_last[1] = g_midi_last[2] = 0U;
}
