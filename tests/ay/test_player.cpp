// Phase 4: AyPlayer tests. usage: test_player [corpus_dir]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <dirent.h>
#include "ay_player.h"
#include "audio_output.h"
#include "mixer_profiles.h"
#include "mod.h"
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
static unsigned long long play(AyPlayer& p, const Byte* d, unsigned n, unsigned samples, Capture* cap, AudioSample* pcm) {
    volatile int ch[3];
    if (!p.open(d, n, kRate, ch)) return 0;
    if (cap) p.setTap(tap, cap);
    unsigned long long h = 1469598103934665603ULL;
    AudioSample s;
    for (unsigned i = 0; i < samples && p.next(s); ++i) {
        h = fnv(h, (unsigned)(unsigned short)s);
        if (pcm) pcm[i] = s;
    }
    return h;
}

// Independent reference of the register-write -> PCM path: machine alone, 64-bit slice maths with real division.
static bool reference(const Byte* d, unsigned n, unsigned samples, AudioSample* out) {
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
            const SignedWord level = (high - previousHigh) * KBeeperSwing / (target - previousTarget);
            previousHigh = high;
            dc += ((level << 16) - dc) / 512;
            mixed += level - ((dc + 32768) >> 16);
        }
        out[i] = mixed;
        previousTarget = target;
    }
    return m.beeperActive();
}

static bool pcmMatches(const AudioSample* actual, const AudioSample* expected, unsigned samples, bool beeper) {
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
    AyFile af; AySong info; static AudioSample pcm[60 * 44100 + 2 * 44100 + 8];
    if (af.open(d, n) != kAyOk || af.song(af.firstSong(), info) != kAyOk) return;
    if (info.length < 100 || info.length > 3000) return;
    volatile int ch[3];
    if (!player->open(d, n, kRate, ch)) return;
    const unsigned body = info.length * (kRate / 50);
    unsigned total = 0; AudioSample s;
    while (total < sizeof pcm / sizeof pcm[0] && player->next(s)) pcm[total++] = s;
    CHECK(total >= body + 2 * kRate - 2 && total <= body + 2 * kRate + 2);
    // Unfaded reference over the same span: the faded tail must be well below it, the body must match it.
    static AudioSample ref[sizeof pcm / sizeof pcm[0]];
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
    static AudioSample a[20000], b[20000];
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
    AudioSample s; unsigned c = 0; while (player->next(s)) ++c;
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

static bool readLoudSample(void*, AudioSample& sample) {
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
        CHECK(encoded == (gain == 0 ? 0x55 : encodeAlaw(static_cast<Pcm16>(limited * int(gain) / 256))));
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
    ay.beeperGain().reset(0);
    beeper.psg().gain().reset(0);
    half.psg().gain().reset(gainForPercent(50));
    half.beeperGain().reset(gainForPercent(50));
    mute.psg().gain().reset(0);
    mute.beeperGain().reset(0);
    bool ayAudible = false, beeperAudible = false, mixMatches = true;
    for (unsigned i = 0; i < 400; ++i) {
        AudioSample a, b, both, quieter, silent;
        if (!ay.next(a) || !beeper.next(b) || !full.next(both) || !half.next(quieter) || !mute.next(silent)) {
            mixMatches = false;
            break;
        }
        ayAudible = ayAudible || a != 0;
        beeperAudible = beeperAudible || b != 0;
        const int summed = int(a) + b;
        mixMatches = mixMatches && !silent && quieter == a / 2 + b / 2 &&
            both == summed;
    }
    CHECK(ayAudible && beeperAudible && mixMatches);
    full.psg().gain().setTarget(0);
    for (unsigned i = 0; i < 300; ++i) {
        AudioSample mixed, isolated;
        CHECK(full.next(mixed) && beeper.next(isolated));
        if (i >= 255) CHECK(mixed == isolated);
    }
    for (unsigned i = 0; i < 300; ++i) { AudioSample sample; CHECK(ay.next(sample)); }
    full.psg().gain().setTarget(256);
    full.beeperGain().setTarget(0);
    for (unsigned i = 0; i < 700; ++i) {
        AudioSample mixed, isolated;
        CHECK(full.next(mixed) && ay.next(isolated));
        if (i >= 299) CHECK(mixed == isolated);
    }
}

static void testMixerProfiles() {
    const int ay[] = {100, 100, 100, 100, 0};
    const int beeper[] = {33, 100, 69, 0, 100};
    for (int i = 0; i < KMixerCustomProfile; ++i) {
        const MixerProfile profile = static_cast<MixerProfile>(i);
        const MixerLevels levels = mixerPreset(profile);
        CHECK(levels.ay == ay[i] && levels.beeper == beeper[i]);
        CHECK(mixerProfile(levels) == profile);
    }
    const MixerLevels custom = {61, 43};
    const MixerLevels saved = restoreMixerLevels(custom);
    CHECK(saved.ay == 61 && saved.beeper == 43 && mixerProfile(saved) == KMixerCustomProfile);
    const MixerLevels legacy = {100, 100};
    const MixerLevels restored = restoreMixerLevels(legacy);
    CHECK(restored.ay == 100 && restored.beeper == 100);
    const MixerLevels corrupt = {-1, 101};
    const MixerLevels defaults = restoreMixerLevels(corrupt);
    CHECK(defaults.ay == 100 && defaults.beeper == 33);
}

static void testDeviceContract() {
    Ay38912 psg;
    psg.reset(AyMachine::kSpectrumAyHz, 8000, KPsgChipYm2149);
    CHECK(psg.chip() == KPsgChipYm2149);
    psg.setDirectSample(0, true, -50000);
    CHECK(psg.renderSample() == 0);
    for (unsigned voice = 0; voice < 3; ++voice)
        psg.setDirectSample(voice, true, 50000);
    CHECK(psg.renderSample() == KPsgAmplitude);
    GainRamp ramp;
    ramp.setTarget(0);
    for (int q = 254; q >= 0; q -= 2)
        CHECK(ramp.apply(256, 2) == q);
    ramp.setTarget(gainForPercent(33));
    for (int q = 1; q <= 84; ++q)
        CHECK(ramp.apply(256, 1) == q);
    CHECK(ramp.apply(256, 1) == 84);
}

struct PsgTestAccess {
    static const Pcm16* fixed(const Ay38912& psg) { return psg.fixedDac_; }
    static const Pcm16* envelope(const Ay38912& psg) { return psg.envelopeDac_; }
    static AudioSample tick(Ay38912& psg) { return psg.renderTick(); }
    static unsigned envelopeLevel(const Ay38912& psg) { return psg.envelopeLevel_; }
    static void advance(Ay38912& psg, Word steps) { psg.advanceEnvelope(steps); }
};

static void testPsgDacs() {
    const Pcm16 ay[] = {0,41,59,86,126,186,264,440,519,840,1197,1527,2042,2602,3300,4096};
    const Pcm16 ym[] = {0,0,19,32,45,57,70,82,100,122,144,165,199,239,279,319,
                        379,455,531,608,724,867,1009,1151,1367,1640,1914,2189,2602,3105,3604,4096};
    for (int chip = KPsgChipAy; chip <= KPsgChipYm2149; ++chip) {
        Ay38912 psg;
        psg.reset(2000000, 8000, static_cast<PsgChip>(chip));
        const bool yamaha = chip == KPsgChipYm2149;
        Byte r[14] = {0}; r[7] = 0xff;
        for (unsigned v = 0; v < 16; ++v) {
            r[8] = static_cast<Byte>(v);
            psg.writeRegisters(r);
            CHECK(PsgTestAccess::fixed(psg)[v] == (yamaha ? ym[2*v+1] : ay[v]));
            CHECK(PsgTestAccess::tick(psg) == PsgTestAccess::fixed(psg)[v]);
        }
        for (unsigned v = 0; v < (yamaha ? 32u : 16u); ++v)
            CHECK(PsgTestAccess::envelope(psg)[v] == (yamaha ? ym[v] : ay[v]));
    }
}

// Reference shape segments from the chip manuals. U/D are ramps, H/L are holds.
static unsigned referenceEnvelope(unsigned shape, unsigned levels, unsigned steps) {
    static const char segments[][3] = {"DL","DL","DL","DL","UL","UL","UL","UL",
                                        "DD","DL","DU","DH","UU","UH","UD","UL"};
    const bool repeating = shape == 8 || shape == 10 || shape == 12 || shape == 14;
    unsigned segment = steps / levels;
    if (!repeating && segment > 1) segment = 1;
    const char action = segments[shape][segment & 1];
    const unsigned position = steps % levels;
    if (action == 'H') return levels - 1;
    if (action == 'L') return 0;
    return action == 'U' ? position : levels - 1 - position;
}

static void testPsgEnvelope() {
    for (int chip = KPsgChipAy; chip <= KPsgChipYm2149; ++chip) {
        const unsigned levels = chip == KPsgChipAy ? 16 : 32;
        const unsigned divider = 256 / levels;
        for (unsigned rate = 8000; rate <= 16000; rate *= 2) {
            for (unsigned shape = 0; shape < 16; ++shape) {
                Ay38912 psg;
                psg.reset(2000000, rate, static_cast<PsgChip>(chip));
                Byte r[14] = {0}; r[7] = 0xff;
                r[8] = r[9] = r[10] = 16;
                r[13] = static_cast<Byte>(shape);
                for (unsigned period = 0; period <= 1; ++period) {
                    r[11] = static_cast<Byte>(period);
                    psg.writeRegisters(r, true);
                    bool matches = true;
                    for (unsigned i = 1; i < 2048; ++i) {
                        const unsigned expected = referenceEnvelope(shape, levels,
                            i * 2000000ULL / (rate * 4 * divider));
                        const AudioSample sample = PsgTestAccess::tick(psg);
                        matches = matches && PsgTestAccess::envelopeLevel(psg) == expected &&
                            sample == 3 * PsgTestAccess::envelope(psg)[expected];
                    }
                    CHECK(matches);
                    psg.writeRegisters(r, true);
                    CHECK(PsgTestAccess::envelopeLevel(psg) == referenceEnvelope(shape, levels, 0));
                }
                PsgTestAccess::advance(psg, 9 * levels + 3);
                CHECK(PsgTestAccess::envelopeLevel(psg) == referenceEnvelope(shape, levels, 9 * levels + 3));
            }
        }
        Ay38912 psg;
        psg.reset(1773400, 8000, static_cast<PsgChip>(chip));
        Byte r[14] = {0}; r[11] = r[12] = 255; r[13] = 10;
        psg.writeRegisters(r, true);
        bool correct = true;
        for (unsigned i = 1; i <= 320000; ++i) {
            PsgTestAccess::tick(psg);
            const unsigned steps = i * 1773400ULL / (32000ULL * divider * 65535);
            correct = correct && PsgTestAccess::envelopeLevel(psg) == referenceEnvelope(10, levels, steps);
        }
        CHECK(correct);
        psg.writeRegisters(r, true);
        unsigned clocks = 0;
        unsigned elapsed = 0;
        unsigned steps = 0;
        for (unsigned i = 1; i <= 4000; ++i) {
            const unsigned period = i & 1 ? 17 : 1;
            r[11] = static_cast<Byte>(period); r[12] = 0;
            psg.writeRegisters(r, false);
            PsgTestAccess::tick(psg);
            const unsigned nextClock = i * 1773400ULL / 32000;
            elapsed += nextClock - clocks;
            clocks = nextClock;
            steps += elapsed / (period * divider);
            elapsed %= period * divider;
            correct = correct && PsgTestAccess::envelopeLevel(psg) == referenceEnvelope(10, levels, steps);
        }
        CHECK(correct);
    }
}

static void testPsgResolution() {
    PsgPreferences preferences;
    const PsgSource vtx(1987654, KPsgChipYm2149);
    CHECK(resolvePsg(preferences, vtx).effective == KPsgChipYm2149);
    CHECK(resolvePsg(preferences, vtx).clockHz == 1987654);
    preferences.requested = KPsgChipAy;
    const PsgConfiguration forced = resolvePsg(preferences, vtx);
    CHECK(forced.effective == KPsgChipAy && forced.detected == KPsgChipYm2149 && forced.reason == KPsgOverride);
    preferences.clock = KPsgClockCpc;
    CHECK(resolvePsg(preferences, vtx).effective == KPsgChipAy && resolvePsg(preferences, vtx).clockHz == 1000000);
    preferences.requested = KPsgChipUnknown;
    preferences.fallback = KPsgChipYm2149;
    CHECK(resolvePsg(preferences, PsgSource(1773400)).reason == KPsgFallback);
    CHECK(resolvePsg(preferences, PsgSource(1773400)).effective == KPsgChipYm2149);
    CHECK(resolvePsg(preferences, PsgSource(1773400, KPsgChipUnknown, KPsgChipAy, KPsgMachine)).effective == KPsgChipAy);
}

static void testPsgPlaybackSnapshot() {
    const SavedPsgPreferences bad = {9, 0, 99};
    const PsgPreferences defaults = restorePsgPreferences(bad);
    CHECK(defaults.requested == KPsgChipUnknown && defaults.fallback == KPsgChipAy && defaults.clock == KPsgClockAuto);
    const SavedPsgPreferences saved = {KPsgChipYm2149, KPsgChipYm2149, KPsgClockMsx};
    PsgPreferences pending = restorePsgPreferences(saved);
    const PsgPreferences playback = pending;
    pending.requested = KPsgChipAy;
    pending.clock = KPsgClockCpc;
    const unsigned active = psgStatusWord(resolvePsg(playback, PsgSource(2000123, KPsgChipAy)));
    CHECK(psgStatusChip(active) == KPsgChipYm2149 && psgStatusClock(active) == 1789773);
    CHECK(psgStatusReason(active) == KPsgOverride && psgStatusClockOverridden(active));
    CHECK(resolvePsg(pending, PsgSource(2000123)).clockHz == 1000000);
}

static void testPsgClockDoesNotChangeBeeper() {
    Byte file[512];
    const Word size = buildSynthetic(file, false);
    const Byte init[] = {0xaf, 0xee, 0x10, 0xd3, 0xfe, 0x18, 0xfa};
    memcpy(file + 0x80, init, sizeof init);
    static AyPlayer original, overridden;
    PsgPreferences preferences;
    preferences.requested = KPsgChipYm2149;
    preferences.clock = KPsgClockAtari;
    for (unsigned rate = 8000; rate <= 16000; rate *= 2) {
        CHECK(original.open(file, size, rate, 0));
        CHECK(overridden.open(file, size, rate, 0, kAyDefaultSong, preferences));
        bool agrees = true;
        for (unsigned i = 0; i < rate / 4; ++i) {
            AudioSample a, b;
            if (!original.next(a) || !overridden.next(b) || a != b ||
                original.machine().clock() != overridden.machine().clock() ||
                original.machine().frames() != overridden.machine().frames() ||
                original.machine().cpu().getRegR() != overridden.machine().cpu().getRegR()) {
                agrees = false;
                break;
            }
        }
        CHECK(agrees && original.machine().beeperActive());
        CHECK(overridden.psg().configuration().clockHz == 2000000 && overridden.psg().chip() == KPsgChipYm2149);
    }
}

static void testVtxChipMetadata() {
    Byte file[22] = {0};
    file[0] = 'a'; file[1] = 'y';
    file[5] = 0x98; file[6] = 0xc3; file[7] = 0x1b;
    file[9] = 50;
    file[12] = 14;
    VtxHeader header;
    CHECK(parseVtx(file, sizeof file, header) && header.chip == KPsgChipAy);
    file[0] = 'y'; file[1] = 'm';
    CHECK(parseVtx(file, sizeof file, header) && header.chip == KPsgChipYm2149);
}

static void testRegisterPlaybackEquivalence() {
    Byte file[512];
    const Word size = buildSynthetic(file, false);
    // Set channel A to maximum fixed volume and leave the mixer disabled.
    const Byte init[] = {0x01, 0xFD, 0xFF, 0x3E, 0x08, 0xED, 0x79,
                         0x06, 0xBF, 0x3E, 0x0F, 0xED, 0x79, 0xC9};
    memcpy(file + 0x80, init, sizeof init);
    Byte registers[14] = {0};
    registers[7] = 0xff;
    registers[8] = 15;
    registers[13] = 0xff;
    VtxHeader header = {};
    header.clock = AyMachine::kSpectrumAyHz;
    header.chip = KPsgChipAy;
    header.rate = 50;
    header.registerBytes = sizeof registers;
    RegisterTrack track = {registers, 1, 50, 14, header.clock, false};
    VtxPlayer vtx(header, registers, 8000);
    VtxPlayer ym(track, 8000);
    static AyPlayer ay;
    CHECK(ay.open(file, size, 8000, 0));
    ay.psg().gain().reset(256);
    CHECK(vtx.psg().chip() == KPsgChipAy && ym.psg().chip() == KPsgChipAy);
    bool matches = true;
    for (int i = 0; i < 160; ++i) {
        if (i == 10) {
            ay.psg().gain().setTarget(0);
            vtx.psg().gain().setTarget(0);
            ym.psg().gain().setTarget(0);
        }
        AudioSample a, b, c;
        if (!ay.next(a) || !vtx.next(b) || !ym.next(c) || a != b || b != c) {
            matches = false;
            break;
        }
    }
    CHECK(matches && ay.psg().gain().current() == 0);
}

static void testRegisterDumpRetrigger() {
    PsgPreferences preferences;
    preferences.requested = KPsgChipYm2149;
    Byte rows[28] = {0};
    rows[7] = rows[21] = 0xff;
    rows[8] = rows[22] = 0x10;
    rows[11] = rows[25] = 74;
    rows[13] = 8;
    for (unsigned repeat = 0; repeat < 2; ++repeat) {
        rows[27] = repeat ? 8 : 0xff;
        Byte planar[28];
        for (unsigned reg = 0; reg < 14; ++reg) {
            planar[2 * reg] = rows[reg];
            planar[2 * reg + 1] = rows[reg + 14];
        }
        VtxHeader header = {};
        header.chip = KPsgChipYm2149;
        header.clock = 2000000;
        header.rate = 50;
        header.registerBytes = sizeof planar;
        const RegisterTrack track = {rows, 2, 50, 14, header.clock, false};
        VtxPlayer vtx(header, planar, 8000);
        VtxPlayer ym(track, 8000, 0, preferences);
        bool equal = true;
        for (unsigned i = 0; i < 160; ++i) {
            AudioSample a, b;
            if (!vtx.next(a) || !ym.next(b) || a != b) { equal = false; break; }
        }
        CHECK(equal);
        CHECK(PsgTestAccess::envelopeLevel(vtx.psg()) == (repeat ? 31u : 28u));
        CHECK(PsgTestAccess::envelopeLevel(ym.psg()) == (repeat ? 31u : 28u));
    }
}

static bool readFilterPeak(void* context, AudioSample& sample) {
    // At output 16, align a full-scale sample with every signed FIR tap.
    static const int taps[7] = {13, -73, 233, -587, 1314, -2953, 10244};
    unsigned& index = *static_cast<unsigned*>(context);
    const unsigned lag = 31 - index++;
    sample = 0;
    if (lag == 15)
        sample = KAudioSourcePeak;
    else for (unsigned i = 0; i < 7; ++i) {
        if (lag == 2 + i * 2 || lag == 28 - i * 2)
            sample = taps[i] > 0 ? KAudioSourcePeak : -KAudioSourcePeak;
    }
    return true;
}

static void testFilterPeak() {
    for (unsigned gain = 128; gain <= 256; gain += 128) {
        unsigned index = 0;
        AudioOutput output(&index, readFilterPeak, true, gain);
        Byte encoded = 0;
        for (int i = 0; i < 16; ++i)
            CHECK(output.next(encoded, gain));
        const int limited = 24576 + (47220 - 24576) / 8;
        CHECK(encoded == encodeAlaw(static_cast<Pcm16>(limited * int(gain) / 256)));
    }
}

static bool readModSample(void* context, AudioSample& sample) {
    return static_cast<ModPlayer*>(context)->next(sample);
}

static void testModOutputUnchanged() {
    Byte mod[1084 + 1024 + 64] = {0};
    mod[43] = 32;  // sample length in words
    mod[45] = 64;  // full volume
    mod[49] = 32;  // loop length in words
    mod[950] = 1;  // one order
    memcpy(mod + 1080, "M.K.", 4);
    for (unsigned voice = 0; voice < 4; ++voice) {
        Byte* note = mod + 1084 + 4 * voice;
        note[0] = 1;
        note[1] = 0xac;
        note[2] = 0x10;
    }
    memset(mod + 2108, 0x80, 32);
    memset(mod + 2140, 0x7f, 32);
    const Word baseline[2][2] = {{0xa8766f45, 0xec05c985}, {0x0962b70f, 0x52d219ed}};
    for (unsigned filtered = 0; filtered < 2; ++filtered) {
        for (unsigned v = 0; v < 2; ++v) {
            ModPlayer player;
            CHECK(player.open(mod, sizeof mod, filtered ? 16000 : 8000));
            const unsigned gain = gainForPercent(v ? 100 : 2);
            AudioOutput output(&player, readModSample, filtered != 0, gain);
            Word hash = 2166136261u;
            for (int i = 0; i < 8000; ++i) {
                Byte code;
                if (!output.next(code, gain)) { hash = 0; break; }
                hash = (hash ^ code) * 16777619u;
            }
            CHECK(hash == baseline[filtered][v]);
        }
    }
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
    testDeviceContract();
    testMixerProfiles();
    testPsgDacs();
    testPsgEnvelope();
    testPsgResolution();
    testPsgPlaybackSnapshot();
    testPsgClockDoesNotChangeBeeper();
    testVtxChipMetadata();
    testRegisterPlaybackEquivalence();
    testRegisterDumpRetrigger();
    testFilterPeak();
    testModOutputUnchanged();
    static Byte f[512]; Word n = buildSynthetic(f, true);
    CHECK(ffEquivalent(f, n, 300));
    if (argc > 1) {
        DIR* d = opendir(argv[1]); struct dirent* e; int files = 0, bad = 0;
        static Byte buf[70000]; static AudioSample pa[44100], pb[44100]; static Capture::Ev evs[2000];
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
            for (unsigned i = 0; i < 44100; ++i) { AudioSample s; if (!p.next(s)) break; pa[i] = s; }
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
