// Interrupt/NMI/HALT/EI/prefix behaviour and T-state tests (docs/AY_IMPLEMENTATION.md 8.3 item 2).
#include "testbus.h"

static int nchecks = 0, nfail = 0;
static bool checkAt(bool ok, int line) { nchecks++; if (!ok) { nfail++; printf("FAIL intr.cpp:%d: ", line); } return ok; }
// CHECK(cond, ((printf args))): message arguments are parenthesised because C++98 has no variadic macros
#define CHECK(cond, args) do { if (!checkAt((cond), __LINE__)) { printf args; printf("\n"); } } while (0)

struct M {
    TestBus bus;
    Z80 cpu;
    M() : cpu(&bus) { cpu.reset(); cpu.setRegSP(0xF000); cpu.setRegPC(0x8000); }
    void put(uint16_t a, const char *bytes, int n) { for (int i = 0; i < n; i++) bus.ram[(uint16_t)(a + i)] = (uint8_t)bytes[i]; }
    uint16_t pushed() { return (uint16_t)((bus.ram[(uint16_t)(cpu.getRegSP() + 1)] << 8) | bus.ram[cpu.getRegSP()]); }
};

static void ackTimes() {
    for (int im = 0; im < 3; im++) {
        M m;
        m.put(0x8000, "\x00", 1); // NOP
        m.cpu.setIM(static_cast<Z80::IntMode>(im)); m.cpu.setIFF1(true); m.cpu.setIFF2(true);
        m.cpu.setRegI(0x80); m.bus.ram[0x80FF] = 0x34; m.bus.ram[0x8100] = 0x12;
        m.bus.intAlways = true;
        m.bus.recording = true;
        m.cpu.execute();
        uint64_t want = 4 + (im == 2 ? 19 : 13);
        CHECK(m.bus.tstates == want, ("IM%d NOP+INT = %lu T, want %lu", im, (unsigned long)m.bus.tstates, (unsigned long)want));
        CHECK(m.cpu.getRegPC() == (im == 2 ? 0x1234 : 0x0038), ("IM%d vector PC=%04x", im, m.cpu.getRegPC()));
        CHECK(!m.cpu.isIFF1() && !m.cpu.isIFF2(), ("IM%d IFF cleared", im));
        CHECK(m.cpu.getRegSP() == 0xEFFE && m.pushed() == 0x8001, ("IM%d pushed %04x SP=%04x", im, m.pushed(), m.cpu.getRegSP()));
        // ordered events: fetch, INTT 7, push hi, push lo, [vector lo, vector hi]
        size_t n = m.bus.log.size();
        CHECK(n == (im == 2 ? 6u : 4u), ("IM%d event count %u", im, (unsigned)n));
        if (n >= 4) {
            CHECK(m.bus.log[1].kind == EV_INTT && m.bus.log[1].n == 7, ("IM%d INTT first", im));
            CHECK(m.bus.log[2].kind == EV_WR && m.bus.log[2].addr == 0xEFFF && m.bus.log[3].addr == 0xEFFE, ("IM%d push order", im));
        }
        if (im == 2 && n == 6)
            CHECK(m.bus.log[4].kind == EV_RD && m.bus.log[4].addr == 0x80FF && m.bus.log[5].addr == 0x8100, ("IM2 vector read order"));
    }
}

static void eiDelay() {
    M m;
    m.put(0x8000, "\xFB\x00\x00", 3); // EI; NOP; NOP
    m.cpu.setIM(static_cast<Z80::IntMode>(1));
    m.bus.intAlways = true;
    m.cpu.execute();
    CHECK(m.cpu.getRegPC() == 0x8001 && m.cpu.isIFF1() && m.bus.tstates == 4, ("EI: no INT right after EI (PC=%04x T=%lu)", m.cpu.getRegPC(), (unsigned long)m.bus.tstates));
    m.cpu.execute();
    CHECK(m.cpu.getRegPC() == 0x0038 && m.pushed() == 0x8002 && m.bus.tstates == 4 + 4 + 13, ("EI: INT after the instruction following EI (PC=%04x pushed=%04x T=%lu)", m.cpu.getRegPC(), m.pushed(), (unsigned long)m.bus.tstates));
}

static void diLosesInt() {
    M m;
    for (int i = 0; i < 40; i++) m.bus.ram[0x8000 + i] = 0;
    m.cpu.setIM(static_cast<Z80::IntMode>(1));
    m.bus.intFrom = 0; m.bus.intTo = 32; // 48K-style 32 T window, interrupts disabled during it
    while (m.bus.tstates < 64) m.cpu.execute();
    CHECK(m.cpu.getRegPC() >= 0x8010, ("DI: INT inside the window must be lost, PC=%04x", m.cpu.getRegPC()));
    m.cpu.setIFF1(true);
    m.cpu.execute();
    CHECK(m.cpu.getRegPC() != 0x0038, ("DI: lost INT does not fire later"));
}

static void haltInt() {
    M m;
    m.put(0x8000, "\x76", 1); // HALT
    m.cpu.setIM(static_cast<Z80::IntMode>(1)); m.cpu.setIFF1(true); m.cpu.setIFF2(true);
    m.bus.intFrom = 40; m.bus.intTo = 72;
    m.cpu.execute();
    CHECK(m.cpu.isHalted() && m.cpu.getRegPC() == 0x8001 && m.bus.tstates == 4, ("HALT executed: PC after HALT, 4 T"));
    uint8_t r0 = m.cpu.getRegR();
    m.cpu.execute();
    CHECK(m.cpu.isHalted() && m.cpu.getRegPC() == 0x8001 && m.bus.tstates == 8 && m.cpu.getRegR() == ((((r0 + 1) & 0x7f) | (r0 & 0x80))), ("HALTed: each execute() burns 4 T, PC fixed, R+1 (T=%lu)", (unsigned long)m.bus.tstates));
    while (m.cpu.isHalted() && m.bus.tstates < 200) m.cpu.execute();
    CHECK(!m.cpu.isHalted() && m.cpu.getRegPC() == 0x0038 && m.pushed() == 0x8001, ("HALT left by INT: pushed PC=%04x (after HALT)", m.pushed()));
    CHECK(m.bus.tstates >= 40 && m.bus.tstates <= 40 + 4 + 13, ("HALT INT accepted at window start +4 (T=%lu)", (unsigned long)m.bus.tstates));
}

static void nmiTest() {
    M m;
    m.put(0x8000, "\x00", 1);
    m.cpu.setIFF1(true); m.cpu.setIFF2(true);
    m.cpu.triggerNMI();
    m.cpu.execute();
    CHECK(m.bus.tstates == 4 + 11 && m.cpu.getRegPC() == 0x0066 && m.pushed() == 0x8001, ("NMI: NOP+NMI = 15 T, PC=0066 (T=%lu PC=%04x)", (unsigned long)m.bus.tstates, m.cpu.getRegPC()));
    CHECK(!m.cpu.isIFF1() && m.cpu.isIFF2(), ("NMI: IFF1 cleared, IFF2 kept"));
    m.put(0x0066, "\xED\x45", 2); // RETN
    stepInstruction(m.cpu);
    CHECK(m.cpu.isIFF1() && m.cpu.getRegPC() == 0x8001, ("RETN restores IFF1 from IFF2, returns to %04x", m.cpu.getRegPC()));
}

static void ldAIR() {
    for (int iff2 = 0; iff2 < 2; iff2++) {
        for (int which = 0; which < 2; which++) {
            M m;
            m.put(0x8000, which ? "\xED\x5F" : "\xED\x57", 2); // LD A,R / LD A,I
            m.cpu.setIFF2(iff2 != 0);
            stepInstruction(m.cpu);
            bool pv = (m.cpu.getFlags() & 0x04) != 0;
            CHECK(pv == (iff2 != 0) && m.bus.tstates == 9, ("LD A,%c: P/V=%d for IFF2=%d, 9 T (T=%lu)", which ? 'R' : 'I', pv, iff2, (unsigned long)m.bus.tstates));
        }
    }
}

static void intWindow() {
    // EX (SP),IX = 23 T, the longest instruction. A level window of >= 23 T cannot fall between two boundaries.
    int missed23 = 0, missed22 = 0;
    for (int w = 1; w < 46; w++) { // INT is sampled after an instruction ends: at 23, 46, ...
        for (int len = 22; len <= 23; len++) {
            M m;
            for (int i = 0; i < 40; i++) { m.bus.ram[0x8000 + 2 * i] = 0xDD; m.bus.ram[0x8001 + 2 * i] = 0xE3; }
            m.cpu.setIM(static_cast<Z80::IntMode>(1)); m.cpu.setIFF1(true);
            m.bus.intFrom = (uint64_t)w; m.bus.intTo = (uint64_t)(w + len);
            bool seen = false;
            while (m.bus.tstates < 200) { m.cpu.execute(); if (m.cpu.getRegPC() == 0x0038) { seen = true; break; } }
            if (!seen) (len == 23 ? missed23 : missed22)++;
        }
    }
    CHECK(missed23 == 0, ("INT window of 23 T missed at %d offsets (must be 0)", missed23));
    CHECK(missed22 > 0, ("a 22 T window is expected to be missable at some offsets (got %d); proves the 32 T requirement", missed22));
}

static void ldirInt() {
    M m;
    m.put(0x8000, "\xED\xB0", 2); // LDIR
    m.cpu.setRegBC(3); m.cpu.setRegHL(0x9000); m.cpu.setRegDE(0xA000);
    m.cpu.setIM(static_cast<Z80::IntMode>(1)); m.cpu.setIFF1(true);
    m.bus.intAlways = true;
    m.cpu.execute(); // ED B0 (one execute() call): one LDI repeat, 21 T, then INT
    CHECK(m.cpu.getRegPC() == 0x0038 && m.pushed() == 0x8000 && m.cpu.getRegBC() == 2, ("LDIR interrupted mid-block: return address is the LDIR (%04x), BC=%u", m.pushed(), m.cpu.getRegBC()));
    CHECK(m.bus.tstates == 21 + 13, ("LDIR: repeat 21 + INT 13 (T=%lu)", (unsigned long)m.bus.tstates));
}

static void ldirTiming() {
    M m;
    m.put(0x8000, "\xED\xB0", 2);
    m.cpu.setRegBC(3); m.cpu.setRegHL(0x9000); m.cpu.setRegDE(0xA000);
    while (m.cpu.getRegBC() != 0) stepInstruction(m.cpu);
    CHECK(m.bus.tstates == 21 + 21 + 16 && m.cpu.getRegPC() == 0x8002, ("LDIR BC=3 = 21+21+16 T (T=%lu)", (unsigned long)m.bus.tstates));
}

static void prefixAtomic() {
    // CB/DD/ED/FD + opcode are handled inside one execute() call, so an INT can never fall between them.
    M m;
    m.put(0x8000, "\xDD\x21\x34\x12", 4); // LD IX,1234
    m.cpu.setIM(static_cast<Z80::IntMode>(1)); m.cpu.setIFF1(true);
    m.bus.intAlways = true;
    m.cpu.execute();
    CHECK(m.cpu.getRegIX() == 0x1234 && m.cpu.getRegPC() == 0x0038 && m.pushed() == 0x8004 && m.bus.tstates == 14 + 13, ("INT only after the whole prefixed instruction (T=%lu)", (unsigned long)m.bus.tstates));
    // A chained prefix (DD DD op) returns from execute() early and must not sample INT either.
    M c;
    c.put(0x8000, "\xDD\xDD\x21\x34\x12", 5);
    c.cpu.setIM(static_cast<Z80::IntMode>(1)); c.cpu.setIFF1(true);
    c.bus.intAlways = true;
    c.cpu.execute();
    CHECK(c.cpu.getRegPC() == 0x8002 && c.bus.tstates == 8, ("no INT inside a DD DD chain (PC=%04x T=%lu)", c.cpu.getRegPC(), (unsigned long)c.bus.tstates));
    c.cpu.execute();
    CHECK(c.cpu.getRegIX() == 0x1234 && c.cpu.getRegPC() == 0x0038 && c.pushed() == 0x8005, ("INT after the chained instruction completes"));
}

static void maskedWhileDI() {
    M m;
    m.put(0x8000, "\xFB\xF3\x00\x00", 4); // EI; DI; NOP
    m.cpu.setIM(static_cast<Z80::IntMode>(1));
    m.bus.intAlways = true;
    m.cpu.execute(); m.cpu.execute(); m.cpu.execute();
    CHECK(m.cpu.getRegPC() == 0x8003, ("EI;DI: INT never accepted (PC=%04x)", m.cpu.getRegPC()));
}

int main() {
    ackTimes(); eiDelay(); diLosesInt(); haltInt(); nmiTest(); ldAIR(); intWindow(); ldirInt(); ldirTiming();
    prefixAtomic(); maskedWhileDI();
    printf("INTR checks=%d failures=%d\n", nchecks, nfail);
    return nfail ? 1 : 0;
}
