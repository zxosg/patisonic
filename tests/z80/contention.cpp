// Contention-hook mini-bus test (docs/AY_IMPLEMENTATION.md 8.3 item 5; Phase 2 host check, Phase 7 gate).
// SpecBus adds ZX Spectrum 48K ULA contention (memory #4000-#7FFF, port #FE pattern) purely from the
// (kind, address, clock-at-entry) the core hands to the bus. The base TestBus is the AY machine bus: no contention.
#include "testbus.h"

static int nchecks = 0, nfail = 0;
static bool checkAt(bool ok, int line) { nchecks++; if (!ok) { nfail++; printf("FAIL contention.cpp:%d: ", line); } return ok; }
#define CHECK(cond, args) do { if (!checkAt((cond), __LINE__)) { printf args; printf("\n"); } } while (0)

static uint32_t ulaDelay(uint64_t clock) {
    static const uint8_t pat[8] = { 6, 5, 4, 3, 2, 1, 0, 0 };
    uint64_t c = clock % 69888u;
    if (c < 14335u || c >= 14335u + 192u * 224u) return 0;
    uint64_t line = (c - 14335u) % 224u;
    return line < 128u ? pat[line % 8u] : 0u;
}

class SpecBus : public TestBus {
public:
    static bool contendedMem(uint16_t a) { return (a & 0xC000) == 0x4000; }
    virtual uint32_t wait(int kind, uint16_t addr) {
        uint64_t t = tstates; // clock at callback entry
        uint32_t extra = 0;
        switch (kind) {
        case EV_FETCH: case EV_RD: case EV_WR:
            return contendedMem(addr) ? ulaDelay(t) : 0;
        case EV_IDLE: // one contention check per idle T-state; n is passed through log.back()
            if (contendedMem(addr)) {
                uint16_t n = recording ? log.back().n : lastIdleN;
                for (uint16_t i = 0; i < n; i++) extra += ulaDelay(t + extra + i);
            }
            return extra;
        case EV_IN: case EV_OUT: {
            bool hi = contendedMem(addr), ula = (addr & 1) == 0;
            if (!hi && !ula) return 0;                        // N:4
            if (!hi && ula) return ulaDelay(t + 1);           // N:1, C:3
            if (hi && ula) {                                  // C:1, C:3
                uint32_t d1 = ulaDelay(t);
                return d1 + ulaDelay(t + 1 + d1);
            }
            for (int i = 0; i < 4; i++) extra += ulaDelay(t + extra + i); // C:1 x4
            return extra;
        }
        }
        return 0;
    }
    uint16_t lastIdleN;
    SpecBus() : lastIdleN(0) {}
    virtual void addressOnBus(uint16_t address, int32_t n) { lastIdleN = (uint16_t)n; TestBus::addressOnBus(address, n); }
};

struct Stream { const char *name; const char *code; int len; uint16_t pc; uint16_t hl, sp, bc; uint8_t a, i; uint64_t base; };

// contract (uncontended) T-states for each stream
static const Stream streams[] = {
    { "NOP",            "\x00", 1,             0x8000, 0x9000, 0xF000, 0x0001, 0, 0x00, 4 },
    { "NOP in contended RAM", "\x00", 1,       0x4000, 0x9000, 0xF000, 0x0001, 0, 0x00, 4 },
    { "LD A,(HL) data 9000", "\x7E", 1,        0x8000, 0x9000, 0xF000, 0x0001, 0, 0x00, 7 },
    { "LD A,(HL) data 4000", "\x7E", 1,        0x8000, 0x4000, 0xF000, 0x0001, 0, 0x00, 7 },
    { "LD (HL),A data 5000", "\x77", 1,        0x8000, 0x5000, 0xF000, 0x0001, 0, 0x00, 7 },
    { "INC (HL) data 6000", "\x34", 1,         0x8000, 0x6000, 0xF000, 0x0001, 0, 0x00, 11 },
    { "PUSH BC SP=8000",  "\xC5", 1,           0x8000, 0x9000, 0x8000, 0x0001, 0, 0x00, 11 },
    { "PUSH BC SP=5000 I=40", "\xC5", 1,       0x8000, 0x9000, 0x5002, 0x0001, 0, 0x40, 11 },
    { "LDIR 1 byte src 4000", "\xED\xB0", 2,   0x8000, 0x4000, 0xF000, 0x0001, 0, 0x00, 16 },
    { "LDIR 2 bytes (one repeat) src 8100", "\xED\xB0", 2, 0x8000, 0x8100, 0xF000, 0x0002, 0, 0x00, 21 },
    { "OUT (FE),A",     "\xD3\xFE", 2,         0x8000, 0x9000, 0xF000, 0x0001, 0x07, 0x00, 11 },
    { "OUT (FD),A",     "\xD3\xFD", 2,         0x8000, 0x9000, 0xF000, 0x0001, 0x07, 0x00, 11 },
    { "IN A,(FE) A=40", "\xDB\xFE", 2,         0x8000, 0x9000, 0xF000, 0x0001, 0x40, 0x00, 11 },
    { "IN A,(FF) A=40", "\xDB\xFF", 2,         0x8000, 0x9000, 0xF000, 0x0001, 0x40, 0x00, 11 },
    { "IN A,(FE) A=80", "\xDB\xFE", 2,         0x8000, 0x9000, 0xF000, 0x0001, 0x80, 0x00, 11 },
    { "IN A,(C) BC=40FE", "\xED\x78", 2,       0x8000, 0x9000, 0xF000, 0x40FE, 0, 0x00, 12 },
    { "IN A,(C) BC=40FF", "\xED\x78", 2,       0x8000, 0x9000, 0xF000, 0x40FF, 0, 0x00, 12 },
    { "IN A,(C) BC=80FE", "\xED\x78", 2,       0x8000, 0x9000, 0xF000, 0x80FE, 0, 0x00, 12 },
};
static const int NS = sizeof(streams) / sizeof(streams[0]);

static void setup(TestBus &b, Z80 &c, const Stream &s, uint64_t startClock) {
    b.clear();
    for (int i = 0; i < s.len; i++) b.ram[(uint16_t)(s.pc + i)] = (uint8_t)s.code[i];
    for (int i = 0; i < 16; i++) b.ram[(uint16_t)(s.hl + i)] = 0xAA;
    b.recording = true;
    b.tstates = startClock;
    c.reset();
    c.setRegPC(s.pc); c.setRegHL(s.hl); c.setRegSP(s.sp); c.setRegBC(s.bc); c.setRegA(s.a); c.setRegI(s.i);
    c.setRegDE(0xA000);
}

// Hand-derived oracle at fixed phases: the delay tables below come from the ULA pattern 6,5,4,3,2,1,0,0.
static void fixedCases() {
    {
        SpecBus b; Z80 c(&b); setup(b, c, streams[1], 14335);
        stepInstruction(c);
        CHECK(b.tstates - 14335 == 10, ("NOP at #4000 at contention start: %lu T, want 4+6", (unsigned long)(b.tstates - 14335)));
    }
    {
        SpecBus b; Z80 c(&b); setup(b, c, streams[1], 14335 + 7);
        stepInstruction(c);
        CHECK(b.tstates - 14342 == 4, ("NOP at #4000 at phase 7 (no delay): %lu T", (unsigned long)(b.tstates - 14342)));
    }
    {
        SpecBus b; Z80 c(&b); setup(b, c, streams[3], 14331); // fetch 4 T, data read starts at clock 14335
        stepInstruction(c);
        CHECK(b.tstates - 14331 == 13, ("LD A,(HL) data #4000: read at contention start 4+3+6 = 13, got %lu", (unsigned long)(b.tstates - 14331)));
    }
    {
        SpecBus b; Z80 c(&b); setup(b, c, streams[10], 14335 - 7); // OUT (FE),A: fetch 4, read n 3 -> port cycle at 14335
        stepInstruction(c);
        // N:1 then C:3 contended at phase 1 -> +5
        CHECK(b.tstates - (14335 - 7) == 11 + 5, ("OUT (FE),A at phase 0: 11+5, got %lu", (unsigned long)(b.tstates - (14335 - 7))));
    }
    {
        SpecBus b; Z80 c(&b); setup(b, c, streams[11], 14335 - 7);
        stepInstruction(c);
        CHECK(b.tstates - (14335 - 7) == 11, ("OUT (FD),A: not contended, got %lu", (unsigned long)(b.tstates - (14335 - 7))));
    }
    {
        SpecBus b; Z80 c(&b); setup(b, c, streams[16], 14335 - 8); // IN A,(C) BC=40FF: fetch ED 4 + op 4 -> port cycle at 14335, all 4 T contended
        stepInstruction(c);
        uint64_t e = 0; for (int i = 0; i < 4; i++) e += ulaDelay(14335 + e + i);
        CHECK(b.tstates - (14335 - 8) == 12 + e && e == 12, ("IN A,(C) BC=40FF per-T contention, got %lu", (unsigned long)(b.tstates - (14335 - 8))));
    }
}

int main() {
    fixedCases();
    static SpecBus sb;
    static TestBus ab;
    static Z80 sc(&sb), ac(&ab);
    int phaseDiffers = 0;
    for (int n = 0; n < NS; n++) {
        const Stream &s = streams[n];
        // AY bus: exact contract timing at any clock, no contention at all
        for (uint64_t clk = 0; clk < 69888; clk += 997) {
            setup(ab, ac, s, clk);
            stepInstruction(ac);
            CHECK(ab.tstates - clk == s.base, ("AY bus %s @%lu: %lu T, want %lu", s.name, (unsigned long)clk, (unsigned long)(ab.tstates - clk), (unsigned long)s.base));
        }
        for (uint64_t clk = 14300; clk < 14300 + 240; clk++) {
            setup(ab, ac, s, clk);
            setup(sb, sc, s, clk);
            stepInstruction(ac);
            stepInstruction(sc);
            // the core's behaviour (ordered callbacks, values, registers) must not depend on timing
            bool same = ab.log.size() == sb.log.size();
            for (size_t i = 0; same && i < ab.log.size(); i++)
                same = ab.log[i].kind == sb.log[i].kind && ab.log[i].addr == sb.log[i].addr &&
                       ab.log[i].val == sb.log[i].val && ab.log[i].n == sb.log[i].n;
            CHECK(same && ac.getRegPC() == sc.getRegPC() && ac.getRegAF() == sc.getRegAF() && ac.getRegHL() == sc.getRegHL(),
                  ("%s @%lu: callback sequence/state differs between buses", s.name, (unsigned long)clk));
            uint64_t dt = sb.tstates - clk, da = ab.tstates - clk;
            CHECK(dt >= da, ("%s @%lu: contended bus faster than AY bus", s.name, (unsigned long)clk));
            bool anyContended = false;
            for (size_t i = 0; i < ab.log.size(); i++) {
                int k = ab.log[i].kind;
                uint16_t a = ab.log[i].addr;
                if (k == EV_IN || k == EV_OUT) anyContended = anyContended || (a & 1) == 0 || SpecBus::contendedMem(a);
                else anyContended = anyContended || SpecBus::contendedMem(a);
            }
            if (!anyContended)
                CHECK(dt == da, ("%s @%lu: no contended address/port touched but timing differs (%lu vs %lu)", s.name, (unsigned long)clk, (unsigned long)dt, (unsigned long)da));
            if (dt != da) phaseDiffers++;
        }
    }
    CHECK(phaseDiffers > 0, ("contention was never applied"));
    printf("CONTENTION checks=%d failures=%d (contended runs=%d)\n", nchecks, nfail, phaseDiffers);
    return nfail ? 1 : 0;
}
