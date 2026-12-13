// Phase 4: AyPlayer tests. usage: test_player [corpus_dir]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <dirent.h>
#include "ay_player.h"
#include "audio_output.h"
#include "synth.h"

static long g_allocs = 0;
static bool g_armed = false;
void* operator new(size_t n) { if (g_armed) ++g_allocs; void* p = malloc(n ? n : 1); if (!p) abort(); return p; }
void* operator new[](size_t n) { if (g_armed) ++g_allocs; void* p = malloc(n ? n : 1); if (!p) abort(); return p; }
void operator delete(void* p) throw() { if (g_armed && p) ++g_allocs; free(p); }
void operator delete[](void* p) throw() { if (g_armed && p) ++g_allocs; free(p); }

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { ++g_fail; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static unsigned long long fnv(unsigned long long h, unsigned v) { return (h ^ v) * 1099511628211ULL; }
static const unsigned kRate = 44100;

struct Capture {
    struct Ev { Word sample; Byte regs[14]; bool restart; };
    Ev* ev; unsigned n, cap;
};
static void tap(void* c, Word s, const Byte* r, bool rs) {
    Capture* cp = static_cast<Capture*>(c);
    if (cp->n < cp->cap) { cp->ev[cp->n].sample = s; memcpy(cp->ev[cp->n].regs, r, 14); cp->ev[cp->n].restart = rs; ++cp->n; }
}

// Plays the song through AyPlayer; returns a hash of PCM, and optionally records the register handoffs and PCM.
static unsigned long long play(AyPlayer& p, const Byte* d, unsigned n, unsigned samples, Capture* cap, Sample* pcm) {
    volatile int ch[3];
    if (!p.open(d, n, kRate, ch)) return 0;
    if (cap) p.setTap(tap, cap);
    unsigned long long h = 1469598103934665603ULL;
    Sample s;
    for (unsigned i = 0; i < samples && p.next(s); ++i) {
        h = fnv(h, (unsigned)(unsigned short)s);
        if (pcm) pcm[i] = s;
    }
    return h;
}

// Independent reference of the register-write -> PCM path: machine alone, 64-bit slice maths with real division.
static bool reference(const Byte* d, unsigned n, unsigned samples, Sample* out) {
    static AyFile f; static AyMachine m;
    f.open(d, n); Word w = 0; m.load(f, f.firstSong(), &w);
    Ay38912 ay; ay.reset(AyMachine::kSpectrumAyHz, kRate);
    Byte img[14]; memset(img, 0, 14); img[7] = 0xFF; ay.writeRegisters(img, false);
    static const Byte mask[14] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF, 0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F};
    const unsigned long long step = ((unsigned long long)AyMachine::kSpectrumCpuHz << 16) / kRate;
    Word previousTarget = 0, previousHigh = 0;
    SignedWord dc = 0;
    for (unsigned i = 0; i < samples; ++i) {
        const Word target = static_cast<Word>((step * (i + 1)) >> 16);
        while (!m.runUntil(target)) {}
        bool any = false, r13 = false; AyWrite x;
        while (m.popWrite(x)) { if (x.reg >= 14) continue; img[x.reg] = x.value & mask[x.reg]; any = true; if (x.reg == 13) r13 = true; }
        if (any) ay.writeRegisters(img, r13);
        SignedWord mixed = ay.renderSample();
        if (m.beeperActive()) {
            const Word high = m.beeperHighClocks(target);
            const SignedWord level = (high - previousHigh) * 8192 / (target - previousTarget);
            previousHigh = high;
            dc += ((level << 16) - dc) / 512;
            mixed += level - ((dc + 32768) >> 16);
        }
        out[i] = static_cast<Sample>(mixed < -32768 ? -32768 : mixed > 32767 ? 32767 : mixed);
        previousTarget = target;
    }
    return m.beeperActive();
}

static bool pcmMatches(const Sample* actual, const Sample* expected, unsigned samples, bool beeper) {
    // In the beeper path the fixed-point reciprocal can round a partial pulse down by one.
    const int tolerance = beeper ? 2 : 0;
    for (unsigned i = 0; i < samples; ++i)
        if (abs(int(actual[i]) - int(expected[i])) > tolerance)
            return false;
    return true;
}

static AyPlayer* player;

// Fade on a real tune: the faded tail is quieter than the body, ends silent, and the body equals the unfaded reference.
static int g_fadeFiles = 0;
static void testFade(const Byte* d, unsigned n) {
    AyFile af; AySong info; static Sample pcm[60 * 44100 + 2 * 44100 + 8];
    if (af.open(d, n) != kAyOk || af.song(af.firstSong(), info) != kAyOk) return;
    if (info.length < 100 || info.length > 3000) return;
    volatile int ch[3];
    if (!player->open(d, n, kRate, ch)) return;
    const unsigned body = info.length * (kRate / 50);
    unsigned total = 0; Sample s;
    while (total < sizeof pcm / sizeof pcm[0] && player->next(s)) pcm[total++] = s;
    CHECK(total >= body + 2 * kRate - 2 && total <= body + 2 * kRate + 2);
    // Unfaded reference over the same span: the faded tail must be well below it, the body must match it.
    static Sample ref[sizeof pcm / sizeof pcm[0]];
    const bool beeper = reference(d, n, total, ref);
    CHECK(pcmMatches(pcm, ref, body, beeper));
    int peakRef = 0, peakTail = 0;
    for (unsigned i = total - kRate / 4; i < total; ++i) {
        int v = pcm[i] < 0 ? -pcm[i] : pcm[i]; if (v > peakTail) peakTail = v;
        v = ref[i] < 0 ? -ref[i] : ref[i]; if (v > peakRef) peakRef = v;
    }
    if (peakRef < 64) return;                        // silent ending: nothing to measure
    ++g_fadeFiles;
    CHECK(peakTail < peakRef / 4);
}

static void testSynthetic() {
    static Byte f[512];
    Word n = buildSynthetic(f, true);
    static Sample a[20000], b[20000];
    unsigned long long h1 = play(*player, f, n, 20000, 0, a);
    unsigned long long h2 = play(*player, f, n, 20000, 0, b);
    CHECK(h1 != 0 && h1 == h2);
    printf("synthetic golden PCM hash: %016llx\n", h1);
    reference(f, n, 20000, b);
    bool same = true; for (int i = 0; i < 20000; ++i) if (a[i] != b[i]) same = false;
    CHECK(same);
    // bad input
    volatile int ch[3];
    CHECK(!player->open(f, 10, kRate, ch) && player->failed());
    CHECK(!player->open(f, n, 0, ch) && player->failed());
    // length ends the song: song length is 100 frames
    CHECK(player->open(f, n, kRate, ch));
    Sample s; unsigned c = 0; while (player->next(s)) ++c;
    const unsigned expected = 100 * kRate / 50 + 2 * kRate;   // declared length + fixed 2 s fade
    printf("synthetic song samples: %u (expected ~%u)\n", c, expected);
    CHECK(c >= expected - 2 && c <= expected + 2);
    CHECK(!player->next(s));
    // allocation-free rendering
    CHECK(player->open(f, n, kRate, ch));
    g_allocs = 0; g_armed = true;
    for (int i = 0; i < 20000; ++i) player->next(s);
    g_armed = false;
    CHECK(g_allocs == 0);
    printf("allocations in next(): %ld\n", g_allocs);
}

static bool readLoudSample(void*, Sample& sample) {
    sample = 32767;
    return true;
}

static void testMasterGain() {
    const int limited = 24576 + ((32767 - 24576) >> 3);
    const unsigned levels[] = {0, 2, 20, 50, 100};
    for (unsigned i = 0; i < sizeof levels / sizeof levels[0]; ++i) {
        const unsigned gain = gainForPercent(levels[i]);
        AudioOutput output(0, readLoudSample, false, gain);
        Byte encoded = 0;
        CHECK(output.next(encoded, gain));
        CHECK(encoded == (gain == 0 ? 0x55 : encodeAlaw(static_cast<Sample>(limited * int(gain) / 256))));
    }
}

static void testMixer() {
    Byte f[512];
    const Word n = buildSynthetic(f, false);
    // Set AY channel A to fixed volume, then toggle the beeper in a loop.
    const Byte code[] = {
        0x01, 0xFD, 0xFF, 0x3E, 0x08, 0xED, 0x79,
        0x06, 0xBF, 0x3E, 0x0F, 0xED, 0x79,
        0xAF, 0xEE, 0x10, 0xD3, 0xFE, 0x18, 0xFA
    };
    memcpy(f + 0x80, code, sizeof code);
    static AyPlayer ay, beeper, full, half, mute;
    AyPlayer* const players[] = {&ay, &beeper, &full, &half, &mute};
    for (unsigned i = 0; i < sizeof players / sizeof players[0]; ++i)
        CHECK(players[i]->open(f, n, kRate, 0));
    CHECK(gainForPercent(0) == 0 && gainForPercent(2) == 5 && gainForPercent(100) == 256);
    const unsigned unity = gainForPercent(100);
    ay.setMix(unity, 0);
    beeper.setMix(0, unity);
    half.setMix(gainForPercent(50), gainForPercent(50));
    mute.setMix(0, 0);
    bool ayAudible = false, beeperAudible = false, mixMatches = true;
    for (unsigned i = 0; i < 400; ++i) {
        Sample a, b, both, quieter, silent;
        if (!ay.next(a) || !beeper.next(b) || !full.next(both) || !half.next(quieter) || !mute.next(silent)) {
            mixMatches = false;
            break;
        }
        ayAudible = ayAudible || a != 0;
        beeperAudible = beeperAudible || b != 0;
        const int summed = int(a) + b;
        mixMatches = mixMatches && !silent && quieter == a / 2 + b / 2 &&
            both == (summed > 32767 ? 32767 : summed < -32768 ? -32768 : summed);
    }
    CHECK(ayAudible && beeperAudible && mixMatches);
}

// Fast-forward must be output-identical to executing the HALT loop.
static bool ffEquivalent(const Byte* d, unsigned n, unsigned frames) {
    static AyFile f; static AyMachine a, b;
    if (f.open(d, n) != kAyOk) return true;
    Word w = 0;
    if (a.load(f, f.firstSong(), &w) != kAyOk) return true;
    b.load(f, f.firstSong(), &w);
    a.setFastForward(true); b.setFastForward(false);
    for (unsigned s = 0; s < frames * 70938u / 5000u; ++s) {
        Word t = (Word)(a.clock() + 5000 + (s * 37) % 900);   // irregular slices
        bool ra, rb;
        do { ra = a.runUntil(t); } while (!ra && a.ringFull() && false);
        rb = b.runUntil(t);
        (void)ra; (void)rb;
        if (a.pendingWrites() != b.pendingWrites() || a.frames() != b.frames()) return false;
        AyWrite x, y;
        while (a.popWrite(x)) { if (!b.popWrite(y) || x.clock != y.clock || x.frame != y.frame || x.reg != y.reg || x.value != y.value) return false; }
        if (b.popWrite(y)) return false;
        if (a.cpu().getRegR() != b.cpu().getRegR() || a.cpu().isHalted() != b.cpu().isHalted()) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    static AyPlayer instance; player = &instance;
    testSynthetic();
    testMixer();
    testMasterGain();
    static Byte f[512]; Word n = buildSynthetic(f, true);
    CHECK(ffEquivalent(f, n, 300));
    if (argc > 1) {
        DIR* d = opendir(argv[1]); struct dirent* e; int files = 0, bad = 0;
        static Byte buf[70000]; static Sample pa[44100], pb[44100]; static Capture::Ev evs[2000];
        while (d && (e = readdir(d))) {
            char path[1024]; snprintf(path, sizeof path, "%s/%s", argv[1], e->d_name);
            FILE* fp = fopen(path, "rb"); if (!fp) continue;
            unsigned len = (unsigned)fread(buf, 1, sizeof buf, fp); fclose(fp);
            AyFile af; if (af.open(buf, len) != kAyOk) continue;
            ++files;
            if (!ffEquivalent(buf, len, 500)) { ++bad; printf("FF MISMATCH %s\n", e->d_name); }
            testFade(buf, len);
            Capture c = {evs, 0, 2000};
            AyPlayer& p = *player; volatile int ch[3];
            if (!p.open(buf, len, kRate, ch)) continue;
            p.setTap(tap, &c);
            for (unsigned i = 0; i < 44100; ++i) { Sample s; if (!p.next(s)) break; pa[i] = s; }
            const bool beeper = reference(buf, len, 44100, pb);
            if (!pcmMatches(pa, pb, 44100, beeper)) { ++bad; printf("PCM MISMATCH %s\n", e->d_name); }
        }
        if (d) closedir(d);
        printf("fade-checked files: %d\n", g_fadeFiles);
        printf("corpus files: %d, mismatches: %d\n", files, bad);
        CHECK(bad == 0);
    }
    printf("%s\n", g_fail ? "FAILED" : "all player checks passed");
    return g_fail != 0;
}
