/**
 * @file font5x7.h
 * @brief Compact 5x7 uppercase/numeric ROM bitmap font & RGB565 palette for 240x240 TFT.
 */
#ifndef MD16_FONT5X7_H
#define MD16_FONT5X7_H

#include <stdint.h>

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8U) << 8) | (((g) & 0xFCU) << 3) | ((b) >> 3)))

#define COL_BG      RGB565(12, 14, 20)
#define COL_BAR     RGB565(26, 30, 40)
#define COL_INK     RGB565(235, 240, 248)
#define COL_DIM     RGB565(130, 140, 160)
#define COL_RED     RGB565(255, 78, 56)
#define COL_GREEN   RGB565(56, 212, 158)
#define COL_AMBER   RGB565(245, 184, 46)
#define COL_GRID    RGB565(38, 44, 58)

/* Returns a 5-column bitmap (bits 0..6 = rows 0..6) for printable ASCII. */
static inline void font5x7_glyph(char ch, uint8_t cols[5]) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    switch (ch) {
        case '0': cols[0]=0x3E; cols[1]=0x51; cols[2]=0x49; cols[3]=0x45; cols[4]=0x3E; break;
        case '1': cols[0]=0x00; cols[1]=0x42; cols[2]=0x7F; cols[3]=0x40; cols[4]=0x00; break;
        case '2': cols[0]=0x42; cols[1]=0x61; cols[2]=0x51; cols[3]=0x49; cols[4]=0x46; break;
        case '3': cols[0]=0x21; cols[1]=0x41; cols[2]=0x45; cols[3]=0x4B; cols[4]=0x31; break;
        case '4': cols[0]=0x18; cols[1]=0x14; cols[2]=0x12; cols[3]=0x7F; cols[4]=0x10; break;
        case '5': cols[0]=0x27; cols[1]=0x45; cols[2]=0x45; cols[3]=0x45; cols[4]=0x39; break;
        case '6': cols[0]=0x3C; cols[1]=0x4A; cols[2]=0x49; cols[3]=0x49; cols[4]=0x30; break;
        case '7': cols[0]=0x01; cols[1]=0x71; cols[2]=0x09; cols[3]=0x05; cols[4]=0x03; break;
        case '8': cols[0]=0x36; cols[1]=0x49; cols[2]=0x49; cols[3]=0x49; cols[4]=0x36; break;
        case '9': cols[0]=0x06; cols[1]=0x49; cols[2]=0x49; cols[3]=0x29; cols[4]=0x1E; break;
        case 'A': cols[0]=0x7E; cols[1]=0x11; cols[2]=0x11; cols[3]=0x11; cols[4]=0x7E; break;
        case 'B': cols[0]=0x7F; cols[1]=0x49; cols[2]=0x49; cols[3]=0x49; cols[4]=0x36; break;
        case 'C': cols[0]=0x3E; cols[1]=0x41; cols[2]=0x41; cols[3]=0x41; cols[4]=0x22; break;
        case 'D': cols[0]=0x7F; cols[1]=0x41; cols[2]=0x41; cols[3]=0x22; cols[4]=0x1C; break;
        case 'E': cols[0]=0x7F; cols[1]=0x49; cols[2]=0x49; cols[3]=0x49; cols[4]=0x41; break;
        case 'F': cols[0]=0x7F; cols[1]=0x09; cols[2]=0x09; cols[3]=0x09; cols[4]=0x01; break;
        case 'G': cols[0]=0x3E; cols[1]=0x41; cols[2]=0x49; cols[3]=0x49; cols[4]=0x7A; break;
        case 'H': cols[0]=0x7F; cols[1]=0x08; cols[2]=0x08; cols[3]=0x08; cols[4]=0x7F; break;
        case 'I': cols[0]=0x00; cols[1]=0x41; cols[2]=0x7F; cols[3]=0x41; cols[4]=0x00; break;
        case 'J': cols[0]=0x20; cols[1]=0x40; cols[2]=0x41; cols[3]=0x3F; cols[4]=0x01; break;
        case 'K': cols[0]=0x7F; cols[1]=0x08; cols[2]=0x14; cols[3]=0x22; cols[4]=0x41; break;
        case 'L': cols[0]=0x7F; cols[1]=0x40; cols[2]=0x40; cols[3]=0x40; cols[4]=0x40; break;
        case 'M': cols[0]=0x7F; cols[1]=0x02; cols[2]=0x0C; cols[3]=0x02; cols[4]=0x7F; break;
        case 'N': cols[0]=0x7F; cols[1]=0x04; cols[2]=0x08; cols[3]=0x10; cols[4]=0x7F; break;
        case 'O': cols[0]=0x3E; cols[1]=0x41; cols[2]=0x41; cols[3]=0x41; cols[4]=0x3E; break;
        case 'P': cols[0]=0x7F; cols[1]=0x09; cols[2]=0x09; cols[3]=0x09; cols[4]=0x06; break;
        case 'Q': cols[0]=0x3E; cols[1]=0x41; cols[2]=0x51; cols[3]=0x21; cols[4]=0x5E; break;
        case 'R': cols[0]=0x7F; cols[1]=0x09; cols[2]=0x19; cols[3]=0x29; cols[4]=0x46; break;
        case 'S': cols[0]=0x46; cols[1]=0x49; cols[2]=0x49; cols[3]=0x49; cols[4]=0x31; break;
        case 'T': cols[0]=0x01; cols[1]=0x01; cols[2]=0x7F; cols[3]=0x01; cols[4]=0x01; break;
        case 'U': cols[0]=0x3F; cols[1]=0x40; cols[2]=0x40; cols[3]=0x40; cols[4]=0x3F; break;
        case 'V': cols[0]=0x1F; cols[1]=0x20; cols[2]=0x40; cols[3]=0x20; cols[4]=0x1F; break;
        case 'W': cols[0]=0x3F; cols[1]=0x40; cols[2]=0x38; cols[3]=0x40; cols[4]=0x3F; break;
        case 'X': cols[0]=0x63; cols[1]=0x14; cols[2]=0x08; cols[3]=0x14; cols[4]=0x63; break;
        case 'Y': cols[0]=0x07; cols[1]=0x08; cols[2]=0x70; cols[3]=0x08; cols[4]=0x07; break;
        case 'Z': cols[0]=0x61; cols[1]=0x51; cols[2]=0x49; cols[3]=0x45; cols[4]=0x43; break;
        case ':': cols[0]=0x00; cols[1]=0x36; cols[2]=0x36; cols[3]=0x00; cols[4]=0x00; break;
        case '.': cols[0]=0x00; cols[1]=0x60; cols[2]=0x60; cols[3]=0x00; cols[4]=0x00; break;
        case ',': cols[0]=0x00; cols[1]=0x50; cols[2]=0x30; cols[3]=0x00; cols[4]=0x00; break;
        case '-': cols[0]=0x08; cols[1]=0x08; cols[2]=0x08; cols[3]=0x08; cols[4]=0x08; break;
        case '+': cols[0]=0x08; cols[1]=0x08; cols[2]=0x3E; cols[3]=0x08; cols[4]=0x08; break;
        case '=': cols[0]=0x14; cols[1]=0x14; cols[2]=0x14; cols[3]=0x14; cols[4]=0x14; break;
        case '%': cols[0]=0x23; cols[1]=0x13; cols[2]=0x08; cols[3]=0x64; cols[4]=0x62; break;
        case '!': cols[0]=0x00; cols[1]=0x00; cols[2]=0x5F; cols[3]=0x00; cols[4]=0x00; break;
        case '[': cols[0]=0x00; cols[1]=0x7F; cols[2]=0x41; cols[3]=0x41; cols[4]=0x00; break;
        case ']': cols[0]=0x00; cols[1]=0x41; cols[2]=0x41; cols[3]=0x7F; cols[4]=0x00; break;
        case '(': cols[0]=0x00; cols[1]=0x1C; cols[2]=0x22; cols[3]=0x41; cols[4]=0x00; break;
        case ')': cols[0]=0x00; cols[1]=0x41; cols[2]=0x22; cols[3]=0x1C; cols[4]=0x00; break;
        case '<': cols[0]=0x08; cols[1]=0x14; cols[2]=0x22; cols[3]=0x41; cols[4]=0x00; break;
        case '>': cols[0]=0x7F; cols[1]=0x3E; cols[2]=0x1C; cols[3]=0x08; cols[4]=0x00; break; /* Solid Play Triangle */
        case '#': cols[0]=0x3E; cols[1]=0x3E; cols[2]=0x3E; cols[3]=0x3E; cols[4]=0x3E; break; /* Solid Stop Square */
        case '^': cols[0]=0x10; cols[1]=0x18; cols[2]=0x1C; cols[3]=0x18; cols[4]=0x10; break; /* Solid Up Arrow */
        case '~': cols[0]=0x04; cols[1]=0x0C; cols[2]=0x1C; cols[3]=0x0C; cols[4]=0x04; break; /* Solid Down Arrow */
        case '*': cols[0]=0x14; cols[1]=0x08; cols[2]=0x3E; cols[3]=0x08; cols[4]=0x14; break;
        case '/': cols[0]=0x20; cols[1]=0x10; cols[2]=0x08; cols[3]=0x04; cols[4]=0x02; break;
        case '|': cols[0]=0x00; cols[1]=0x00; cols[2]=0x7F; cols[3]=0x00; cols[4]=0x00; break;
        case '_': cols[0]=0x40; cols[1]=0x40; cols[2]=0x40; cols[3]=0x40; cols[4]=0x40; break;
        case '?': cols[0]=0x02; cols[1]=0x01; cols[2]=0x51; cols[3]=0x09; cols[4]=0x06; break;
        case '&': cols[0]=0x36; cols[1]=0x49; cols[2]=0x55; cols[3]=0x22; cols[4]=0x50; break;
        default:  cols[0]=0x00; cols[1]=0x00; cols[2]=0x00; cols[3]=0x00; cols[4]=0x00; break;
    }
}

#endif /* MD16_FONT5X7_H */
