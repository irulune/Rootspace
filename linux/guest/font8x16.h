// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * Compact 5x7 uppercase/ASCII glyph rasterizer (scaled 2x to 10x14 cells) for the
 * Arch Linux ARM live boot & pacman setup console rendered directly to /run/rootspace/fb0.raw.
 * Clean-room bitmaps (5 bits wide, 7 rows tall).
 */
#pragma once

#include <stdint.h>

static inline void glyph_5x7(char c, uint8_t out[7]) {
    /* Minimal crisp 5x7 bitmap font covering printable ASCII */
    switch (c) {
        case ' ': { uint8_t g[7]={0,0,0,0,0,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '!': { uint8_t g[7]={4,4,4,4,4,0,4}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '"': { uint8_t g[7]={10,10,0,0,0,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '#': { uint8_t g[7]={10,31,10,10,31,10,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '$': { uint8_t g[7]={4,15,20,14,5,30,4}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '%': { uint8_t g[7]={25,26,4,4,11,19,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '&': { uint8_t g[7]={12,18,12,21,18,13,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '\'':{ uint8_t g[7]={4,4,0,0,0,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '(': { uint8_t g[7]={2,4,8,8,8,4,2}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case ')': { uint8_t g[7]={8,4,2,2,2,4,8}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '*': { uint8_t g[7]={0,4,21,14,21,4,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '+': { uint8_t g[7]={0,4,4,31,4,4,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case ',': { uint8_t g[7]={0,0,0,0,4,4,8}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '-': { uint8_t g[7]={0,0,0,31,0,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '.': { uint8_t g[7]={0,0,0,0,0,12,12}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '/': { uint8_t g[7]={1,2,2,4,8,8,16}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '0': { uint8_t g[7]={14,17,19,21,25,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '1': { uint8_t g[7]={4,12,4,4,4,4,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '2': { uint8_t g[7]={14,17,1,2,4,8,31}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '3': { uint8_t g[7]={31,2,4,2,1,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '4': { uint8_t g[7]={2,6,10,18,31,2,2}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '5': { uint8_t g[7]={31,16,30,1,1,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '6': { uint8_t g[7]={6,8,16,30,17,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '7': { uint8_t g[7]={31,1,2,4,8,8,8}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '8': { uint8_t g[7]={14,17,17,14,17,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '9': { uint8_t g[7]={14,17,17,15,1,2,12}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case ':': { uint8_t g[7]={0,12,12,0,12,12,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case ';': { uint8_t g[7]={0,12,12,0,4,4,8}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '<': { uint8_t g[7]={2,4,8,16,8,4,2}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '=': { uint8_t g[7]={0,0,31,0,31,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '>': { uint8_t g[7]={8,4,2,1,2,4,8}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '?': { uint8_t g[7]={14,17,1,2,4,0,4}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '@': { uint8_t g[7]={14,17,23,21,23,16,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'A': case 'a': { uint8_t g[7]={14,17,17,31,17,17,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'B': case 'b': { uint8_t g[7]={30,17,17,30,17,17,30}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'C': case 'c': { uint8_t g[7]={14,17,16,16,16,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'D': case 'd': { uint8_t g[7]={28,18,17,17,17,18,28}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'E': case 'e': { uint8_t g[7]={31,16,16,30,16,16,31}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'F': case 'f': { uint8_t g[7]={31,16,16,30,16,16,16}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'G': case 'g': { uint8_t g[7]={14,17,16,23,17,17,15}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'H': case 'h': { uint8_t g[7]={17,17,17,31,17,17,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'I': case 'i': { uint8_t g[7]={14,4,4,4,4,4,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'J': case 'j': { uint8_t g[7]={7,2,2,2,2,18,12}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'K': case 'k': { uint8_t g[7]={17,18,20,24,20,18,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'L': case 'l': { uint8_t g[7]={16,16,16,16,16,16,31}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'M': case 'm': { uint8_t g[7]={17,27,21,21,17,17,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'N': case 'n': { uint8_t g[7]={17,25,21,19,17,17,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'O': case 'o': { uint8_t g[7]={14,17,17,17,17,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'P': case 'p': { uint8_t g[7]={30,17,17,30,16,16,16}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'Q': case 'q': { uint8_t g[7]={14,17,17,17,21,18,13}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'R': case 'r': { uint8_t g[7]={30,17,17,30,20,18,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'S': case 's': { uint8_t g[7]={15,16,16,14,1,1,30}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'T': case 't': { uint8_t g[7]={31,4,4,4,4,4,4}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'U': case 'u': { uint8_t g[7]={17,17,17,17,17,17,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'V': case 'v': { uint8_t g[7]={17,17,17,17,17,10,4}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'W': case 'w': { uint8_t g[7]={17,17,17,21,21,27,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'X': case 'x': { uint8_t g[7]={17,17,10,4,10,17,17}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'Y': case 'y': { uint8_t g[7]={17,17,10,4,4,4,4}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case 'Z': case 'z': { uint8_t g[7]={31,1,2,4,8,16,31}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '[': { uint8_t g[7]={14,8,8,8,8,8,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '\\':{ uint8_t g[7]={16,8,8,4,2,2,1}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case ']': { uint8_t g[7]={14,2,2,2,2,2,14}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '^': { uint8_t g[7]={4,10,17,0,0,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '_': { uint8_t g[7]={0,0,0,0,0,0,31}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '{': { uint8_t g[7]={6,8,8,16,8,8,6}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '|': { uint8_t g[7]={4,4,4,4,4,4,4}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '}': { uint8_t g[7]={12,2,2,1,2,2,12}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        case '~': { uint8_t g[7]={0,0,8,21,2,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
        default:  { uint8_t g[7]={0,0,0,0,0,0,0}; for(int i=0;i<7;i++) out[i]=g[i]; return; }
    }
}
