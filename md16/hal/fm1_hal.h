/**
 * @file fm1_hal.h
 * @brief Platform-neutral Hardware Abstraction Layer for MD-16 (AC791N / WASM / Native).
 *
 * Keeps core DSP and sequencer code 100% portable across JieLi AC791N (m-vave/fm1_open),
 * browser WASM/WebAudio, and native Linux/macOS/Windows test harnesses.
 */
#ifndef MD16_FM1_HAL_H
#define MD16_FM1_HAL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Audio format constants (44.1 kHz, 64-sample internal DSP blocks; 2x64 = FM1_BLOCK_FRAMES 128) */
#define MD16_SAMPLE_RATE       44100U
#define MD16_HALF_SAMPLE_RATE  22050U
#define MD16_BLOCK_SIZE        64U
#define MD16_HW_BLOCK_FRAMES   128U /* Matches official fm1_block.h FM1_BLOCK_FRAMES */
#define MD16_NUM_TRACKS        16U
#define MD16_MAX_ACTIVE_VOICE  12U

/* SRAM-resident attributes matching official m-vave/fm1_open linker.ld.in & fm1.h */
#if !defined(FM1_HOST_TEST) && !defined(__EMSCRIPTEN__)
#define MD16_AT_RAM     __attribute__((section(".volatile_ram_code"), noinline, used))
#define MD16_AUDIO_DATA __attribute__((section(".volatile_ram.fm1"), aligned(4)))
#define MD16_CACHE_RAM  __attribute__((section(".cache_ram_bss"), aligned(4)))
#define MD16_MEM_BARRIER() __sync_synchronize()
#else
#define MD16_AT_RAM
#define MD16_AUDIO_DATA
#define MD16_CACHE_RAM
#define MD16_MEM_BARRIER() __sync_synchronize()
#endif

/* Display dimensions (M-VAVE FM-1 240x240 RGB565 TFT) */
#define MD16_TFT_WIDTH   240U
#define MD16_TFT_HEIGHT  240U
#define MD16_TFT_STRIP_H 16U

/* 1 MB Flash user bank geometry (4 Banks x 2 A/B slots x 36 KB = 288 KB) */
#define MD16_FLASH_BANK_COUNT   4U
#define MD16_FLASH_BANK_SECTORS 9U
#define MD16_FLASH_SECTOR_BYTES 4096U
#define MD16_FLASH_BANK_BYTES   (MD16_FLASH_BANK_SECTORS * MD16_FLASH_SECTOR_BYTES)

/* Platform HAL callbacks implemented by hal_ac791n.c / hal_wasm.c / native tests */
void     fm1_hal_init(void);
uint32_t fm1_hal_millis(void);
void     fm1_hal_dcache_clean(const void *addr, size_t len);
void     fm1_hal_dcache_invalidate(void *addr, size_t len);
uint32_t fm1_hal_flash_size(void);
bool     fm1_hal_flash_read(uint32_t offset, void *dst, size_t len);
bool     fm1_hal_flash_erase_sector(uint32_t offset);
bool     fm1_hal_flash_write_page(uint32_t offset, const void *src, size_t len);
void     fm1_hal_tft_blit_strip(uint16_t y, uint16_t h, const uint16_t *rgb565);
void     fm1_hal_tft_blit_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *rgb565);
void     fm1_hal_midi_send(uint8_t status, uint8_t d1, uint8_t d2);

#ifdef __cplusplus
}
#endif

#endif /* MD16_FM1_HAL_H */
