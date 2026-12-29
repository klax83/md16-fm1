/**
 * @file hal_ac791n.c
 * @brief JieLi AC791N hardware HAL wired directly to official m-vave/fm1_open SDK (`fm1.h`).
 */
#include "fm1_hal.h"

#if !defined(FM1_HOST_TEST) && !defined(__EMSCRIPTEN__)
#include "fm1.h"

void fm1_hal_init(void) {
    fm1_controls_init();
    fm1_screen_init();
}

uint32_t fm1_hal_millis(void) {
    return fm1_millis();
}

MD16_AT_RAM void fm1_hal_dcache_clean(const void *addr, size_t len) {
    (void)addr; (void)len;
    /* Keep RAM-safe compiler/CPU barrier (fm1_device_fence lives in Flash .text) */
    __sync_synchronize();
}

MD16_AT_RAM void fm1_hal_dcache_invalidate(void *addr, size_t len) {
    (void)addr; (void)len;
    __sync_synchronize();
}

uint32_t fm1_hal_flash_size(void) {
    return fm1_flash_size();
}

bool fm1_hal_flash_read(uint32_t offset, void *dst, size_t len) {
    return fm1_flash_read(offset, dst, len) == FM1_FLASH_OK;
}

bool fm1_hal_flash_erase_sector(uint32_t offset) {
    return fm1_flash_erase(offset) == FM1_FLASH_OK;
}

bool fm1_hal_flash_write_page(uint32_t offset, const void *src, size_t len) {
    return fm1_flash_write(offset, src, len) == FM1_FLASH_OK;
}

void fm1_hal_tft_blit_strip(uint16_t y, uint16_t h, const uint16_t *rgb565) {
    /* Use synchronous fm1_screen_blit() (fm1_screen_submit mutates buffer in-place) */
    (void)fm1_screen_blit(0U, y, MD16_TFT_WIDTH, h, rgb565, (size_t)MD16_TFT_WIDTH * h);
}

void fm1_hal_tft_blit_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *rgb565) {
    if (!rgb565 || w == 0U || h == 0U) return;
    (void)fm1_screen_blit(x, y, w, h, rgb565, (size_t)w * h);
}

void fm1_hal_midi_send(uint8_t status, uint8_t d1, uint8_t d2) {
    if (status < 0x80U || status == 0xF0U || status == 0xF7U) return;
    uint8_t msg[3] = { status, d1, d2 };
    size_t len = 3U;
    if (status >= 0xF8U) {
        len = 1U;
    } else if ((status >= 0xC0U && status <= 0xDFU) || status == 0xF1U || status == 0xF3U) {
        len = 2U;
    }
    (void)fm1_midi_send(msg, len);
}
#endif
