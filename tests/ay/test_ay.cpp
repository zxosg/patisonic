// Parser robustness, machine behaviour and zero-allocation tests. usage: test_ay [corpus_dir]
// Build with -fsanitize=address,undefined for the parser acceptance run (see Makefile target "sanitize").
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <dirent.h>
#include "ay_machine.h"

static long g_allocs = 0;
static bool g_armed = false;
void* operator new(size_t n) { if (g_armed) ++g_allocs; void* p = malloc(n ? n : 1); if (!p) abort(); return p; }
void* operator new[](size_t n) { if (g_armed) ++g_allocs; void* p = malloc(n ? n : 1); if (!p) abort(); return p; }
void operator delete(void* p) throw() { if (g_armed && p) ++g_allocs; free(p); }
void operator delete[](void* p) throw() { if (g_armed && p) ++g_allocs; free(p); }

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static Byte* put16(Byte* p, unsigned v) { p[0] = Byte(v >> 8); p[1] = Byte(v); return p; }
static void rel(Byte* f, unsigned field, unsigned target) { put16(f + field, (target - field) & 0xFFFF); }

// Minimal valid file: one song, one block holding "LD A,7; OUT (FD),... " style AY writes via port 0xFFFD/0xBFFD.
static Word buildSynthetic(Byte* f, bool withPlay) {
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

static AyMachine* machine;

static void exercise(const Byte* d, Word n, bool run) {
    AyFile file;
    if (file.open(d, n) != kAyOk)
        return;
    char buf[16];
    file.author(buf, sizeof buf); file.misc(buf, sizeof buf);
    for (Word s = 0; s < file.songCount(); ++s) {
        file.songName(s, buf, sizeof buf);
        AySong song;
        if (file.song(s, song) != kAyOk)
            continue;
        AyBlockIter it; AyBlock b; Word w = 0;
        file.firstBlock(song, it);
        while (file.nextBlock(it, b, &w)) {
            for (Word i = 0; i < b.length; ++i) w += b.data[i] & 1;   // touch every byte (ASAN)
            if (static_cast<unsigned long>(b.address) + b.length > 0x10000) { CHECK(false); break; }
        }
        if (run && s == 0) {
            w = 0;
            if (machine->load(file, s, &w) == kAyOk) {
                AyWrite x;
                for (int f = 0; f < 3; ++f) {
                    machine->runUntil(machine->clock() + 70938);
                    while (machine->popWrite(x)) {}
                }
            }
        }
    }
}

static void testSynthetic() {
    static Byte f[512];
    Word n = buildSynthetic(f, true);
    AyFile file;
    CHECK(file.open(f, n) == kAyOk);
    CHECK(file.songCount() == 1);
    char name[16];
    CHECK(file.songName(0, name, sizeof name) == 4 && strcmp(name, "Song") == 0);
    CHECK(file.author(name, 3) == 2 && strcmp(name, "Au") == 0);   // truncated and terminated
    Word w = 0;
    CHECK(machine->load(file, 0, &w) == kAyOk);
    CHECK(w == 0);
    CHECK(machine->ram()[0] == 0xF3 && machine->ram()[0x38] == 0xFB && machine->ram()[0x200] == 0xFF);
    CHECK(machine->cpu().getRegSP() == 0xF000);
    CHECK(machine->cpu().getRegIX() == 0x1234 && machine->cpu().getRegBCx() == 0x1234);

    // Frames: first INT one period after start, writes counted per frame, play counter increments.
    CHECK(machine->runUntil(70938 * 4 + 200));
    AyWrite x; int reg0[8], n0 = 0, initWrites = 0;
    while (machine->popWrite(x)) {
        if (x.frame == 0) ++initWrites;
        else if (x.reg == 0 && n0 < 8) reg0[n0++] = x.value;
    }
    CHECK(initWrites == 1);          // only the reg-7 data write; the register select produces no event
    CHECK(machine->frames() == 4);
    CHECK(n0 == 4 && reg0[0] == 1 && reg0[3] == 4);
    CHECK(machine->spectrumMode() && !machine->cpcMode());

    // Ring back-pressure: with nothing draining, runUntil must stop instead of overwriting.
    CHECK(machine->load(file, 0, &w) == kAyOk);
    bool reached = machine->runUntil(70938UL * 1000);
    CHECK(!reached || machine->pendingWrites() < AyMachine::kRingSize);
    CHECK(machine->pendingWrites() <= AyMachine::kRingSize - 1);
}

static void testCpc() {
    static Byte f[512];
    Word n = buildSynthetic(f, false);
    // CPC: latch 7 via F4xx, select via F6C0, latch 0x38, write via F680.
    static const Byte init[] = {0x01, 0x01, 0xF4, 0x3E, 0x07, 0xED, 0x79, 0x01, 0x00, 0xF6, 0x3E, 0xC0, 0xED, 0x79,
                                0x01, 0x01, 0xF4, 0x3E, 0x38, 0xED, 0x79, 0x01, 0x00, 0xF6, 0x3E, 0x80, 0xED, 0x79, 0xC9};
    memcpy(f + 0x80, init, sizeof init);
    AyFile file; Word w = 0;
    CHECK(file.open(f, n) == kAyOk);
    CHECK(machine->load(file, 0, &w) == kAyOk);
    CHECK(machine->runUntil(500));
    AyWrite x;
    CHECK(machine->popWrite(x) && x.reg == 7 && x.value == 0x38);
    CHECK(!machine->popWrite(x));
    CHECK(machine->cpcMode() && !machine->spectrumMode());
    CHECK(machine->framePeriod() == 40000 && machine->cpuHz() == 2000000 && machine->ayClockHz() == 1000000);
}

static void testParserLimits() {
    static Byte f[512];
    Word n = buildSynthetic(f, true);
    AyFile file;
    CHECK(file.open(f, 19) == kAyTooSmall);
    f[0] = 'X'; CHECK(file.open(f, n) == kAyBadTag); f[0] = 'Z';
    // zero offset for the song table
    Byte save[2] = {f[18], f[19]}; f[18] = f[19] = 0;
    CHECK(file.open(f, n) == kAyBadOffset);
    f[18] = save[0]; f[19] = save[1];
    CHECK(file.open(f, n) == kAyOk);
    AySong s;
    CHECK(file.song(1, s) == kAyBadSong);
    // block length beyond 64 KB is clamped with a warning
    put16(f + 0x60, 0xFFF0); put16(f + 0x62, 0x100);
    CHECK(file.song(0, s) == kAyOk);
    AyBlockIter it; AyBlock b; Word w = 0;
    file.firstBlock(s, it);
    CHECK(file.nextBlock(it, b, &w) && b.length == 0x10 && (w & kAyWarnBlockClamped));
    // block data beyond the file end is truncated with a warning
    put16(f + 0x60, 0x8000); put16(f + 0x62, 0x1000); w = 0;
    file.firstBlock(s, it);
    CHECK(file.nextBlock(it, b, &w) && b.length < 0x1000 && (w & kAyWarnBlockTruncated));
    // oversized input rejected
    static Byte big[kAyMaxFileSize + 8];
    memcpy(big, f, 512);
    CHECK(file.open(big, kAyMaxFileSize + 1) != kAyOk);
}

static void testMutations(const Byte* base, Word n) {
    static Byte m[1024];
    // every truncation length
    for (Word len = 0; len <= n; ++len) { memcpy(m, base, len); exercise(m, len, len % 8 == 0); }
    // deterministic random byte mutations
    unsigned rng = 12345;
    for (int i = 0; i < 20000; ++i) {
        memcpy(m, base, n);
        int muts = 1 + (rng >> 29);
        for (int k = 0; k < muts; ++k) {
            rng = rng * 1664525u + 1013904223u;
            m[(rng >> 8) % n] = Byte(rng >> 24);
        }
        rng = rng * 1664525u + 1013904223u;
        exercise(m, Word(n - ((rng >> 8) % 8 == 0 ? (rng >> 12) % 16 : 0)), i % 16 == 0);
    }
}

static void testRealFiles(const char* dir) {
    DIR* d = opendir(dir);
    if (!d) return;
    static Byte buf[kAyMaxFileSize + 1];
    int files = 0;
    while (struct dirent* e = readdir(d)) {
        size_t l = strlen(e->d_name);
        if (l < 3 || strcmp(e->d_name + l - 3, ".ay") != 0) continue;
        char path[1024]; snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE* f = fopen(path, "rb"); if (!f) continue;
        Word n = Word(fread(buf, 1, sizeof buf, f)); fclose(f);
        ++files;
        exercise(buf, n, true);
        // truncations of real files at a spread of lengths, including every length of the header region
        for (Word len = 0; len < n; len += (len < 256 ? 1 : 97)) exercise(buf, len, false);
    }
    closedir(d);
    printf("real files exercised: %d\n", files);
}

static void testNoAllocation(const Byte* d, Word n) {
    AyFile file;
    CHECK(file.open(d, n) == kAyOk);
    Word w = 0;
    g_allocs = 0; g_armed = true;
    CHECK(machine->load(file, 0, &w) == kAyOk);
    AyWrite x;
    for (int fr = 0; fr < 500; ++fr) {
        machine->runUntil(machine->clock() + 70938);
        while (machine->popWrite(x)) {}
    }
    char name[8];
    file.songName(0, name, sizeof name);
    g_armed = false;
    CHECK(g_allocs == 0);
    printf("allocations after init: %ld\n", g_allocs);
}

int main(int argc, char** argv) {
    static AyMachine instance;
    machine = &instance;
    testSynthetic();
    testCpc();
    testParserLimits();
    static Byte f[512];
    Word n = buildSynthetic(f, true);
    testMutations(f, n);
    n = buildSynthetic(f, false);
    testMutations(f, n);
    testNoAllocation(f, n);
    if (argc > 1) testRealFiles(argv[1]);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
