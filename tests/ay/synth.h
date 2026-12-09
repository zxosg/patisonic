// Synthetic one-song .ay builders shared by the host tests.
#ifndef AY_TEST_SYNTH_H
#define AY_TEST_SYNTH_H
#ifndef __EPOC32__
#include <string.h>   // the ER5 benchmark supplies its own memset/memcpy
#endif
#include "ay_file.h"

static inline Byte* put16(Byte* p, unsigned v) { p[0] = Byte(v >> 8); p[1] = Byte(v); return p; }
static inline void rel(Byte* f, unsigned field, unsigned target) { put16(f + field, (target - field) & 0xFFFF); }

// Minimal valid file: one song, one block holding "LD A,7; OUT (FD),... " style AY writes via port 0xFFFD/0xBFFD.
static inline Word buildSynthetic(Byte* f, bool withPlay) {
    memset(f, 0, 512);
    memcpy(f, "ZXAYEMUL", 8);
    f[8] = 0; f[9] = 3;
    rel(f, 12, 0x100); rel(f, 14, 0x108);
    f[16] = 0; f[17] = 0;
    rel(f, 18, 0x20);
    rel(f, 0x20, 0x110);                // song name
    rel(f, 0x22, 0x30);                 // song data
    put16(f + 0x30 + 4, 100);
    f[0x30 + 8] = 0x12; f[0x30 + 9] = 0x34;
    rel(f, 0x30 + 10, 0x50);            // points
    rel(f, 0x30 + 12, 0x60);            // blocks
    put16(f + 0x50, 0xF000); put16(f + 0x52, 0x8000); put16(f + 0x54, withPlay ? 0x8010 : 0);
    put16(f + 0x60, 0x8000); put16(f + 0x62, 0x40); rel(f, 0x64, 0x80);
    put16(f + 0x66, 0);
    // init: select reg 7, write 0x38; if no play, also loop writing reg 0 forever
    static const Byte init[] = {0x01, 0xFD, 0xFF, 0x3E, 0x07, 0xED, 0x79, 0x01, 0xFD, 0xBF, 0x3E, 0x38, 0xED, 0x79, 0xC9};
    memcpy(f + 0x80, init, sizeof init);
    // play: reg 0 <- A+1 counter at 0x9000, via same ports
    static const Byte play[] = {0x3A, 0x00, 0x90, 0x3C, 0x32, 0x00, 0x90, 0x01, 0xFD, 0xFF, 0xAF, 0xED, 0x79,
                                0x01, 0xFD, 0xBF, 0x3A, 0x00, 0x90, 0xED, 0x79, 0xC9};
    memcpy(f + 0x90, play, sizeof play);
    memcpy(f + 0x100, "Author", 7); memcpy(f + 0x108, "Misc", 5); memcpy(f + 0x110, "Song", 5);
    return 0x120;
}

#endif
