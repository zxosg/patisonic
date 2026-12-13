#ifndef NETBOOK_AY_MACHINE_H
#define NETBOOK_AY_MACHINE_H
// 64 KB ZXAYEMUL virtual machine on the shared Z80 core (third_party/z80cpp). Produces timestamped AY register
// writes; it does not synthesise audio and does not know about Ay38912. No allocation after construction.
// Behaviour follows the ZXAYEMUL description and Game Music Emu's Ay_Emu (behavioural reference, no code copied).
#include "ay_file.h"

// Static bus (Q9): the Z80 core calls AyMachine directly instead of through Z80operations virtuals, so the bus
// methods inline into the core. third_party/z80cpp/z80.cpp is compiled inside ay_machine.cpp (not as its own unit).
#define Z80_BUS_CLASS AyMachine
#include "z80.h"

struct AyWrite {
    Word clock;   // CPU T-states since song start at the start of the OUT cycle (wraps; compare by difference)
    Word frame;   // number of frame interrupts raised before this write (0 = INIT period)
    Byte reg;     // 0..15 (the register-select latch & 0x0F)
    Byte value;
};

class AyMachine {
public:
    // Enumerators, not static const members: ER5's GCC 3.0 needs an out-of-class definition for odr-used ones.
    enum {
        kSpectrumCpuHz = 3546900,
        kCpcCpuHz = 2000000,
        kSpectrumAyHz = 1773400,   // PatiSonic's existing AY clock (GME uses 1773450)
        kCpcAyHz = 1000000,
        kFramesPerSecond = 50,
        kIntLength = 32,           // T-states the INT line stays active each frame
        kRingSize = 256            // power of two
    };

    AyMachine();
    // Builds the 64 KB image, registers and the 0x0000 stub for one song. Fixed buffers only.
    AyStatus load(const AyFile& file, Word song, Word* warnings);

    // Runs whole instructions until clock() reaches target or the write ring fills. Returns true when the target was
    // reached. An instruction may overshoot the target by up to 23 T (INT acknowledge adds up to 19).
    bool runUntil(Word target);

    // HALT fast-forward (default on): while the CPU idles in HALT outside the INT window, the clock jumps in whole
    // 4 T steps (R advanced to match) to the cycle before the frame boundary or the target. Output-identical to
    // executing the HALT loop; the switch exists so tests can prove that.
    void setFastForward(bool on) { fastForward_ = on; }

    Word clock() const { return clock_; }
    Word frames() const { return frames_; }
    bool cpcMode() const { return cpc_; }
    bool spectrumMode() const { return spectrum_; }
    bool beeperActive() const { return beeperActive_; }
    // Cumulative high T-states at the most recent runUntil() target. The last OUT may be past the target.
    Word beeperHighClocks(Word target) const;
    Word cpuHz() const { return cpc_ ? kCpcCpuHz : kSpectrumCpuHz; }
    Word ayClockHz() const { return cpc_ ? kCpcAyHz : kSpectrumAyHz; }
    Word framePeriod() const { return period_; }
    Word nextFrameClock() const { return nextFrame_; }
    Word frameStartClock() const { return frameStart_; }
    // True when the write ring is full and the caller must drain it before runUntil() can progress.
    bool ringFull() const { return ringCount() >= kRingSize - 1; }
    Word pendingWrites() const { return ringCount(); }
    bool popWrite(AyWrite& out);

    const Byte* ram() const { return ram_; }
    const Z80& cpu() const { return cpu_; }
    // Benchmark/test access: run a flat 64 KB machine (no song loaded, INT never active unless frames start).
    Byte* ramForTest() { return ram_; }
    Z80& cpuForTest() { return cpu_; }
    // Push the next frame interrupt ~2^30 T away and drop the INT window; call before each short slice so a flat
    // run (ZEXDOC, micro loops) never sees an interrupt even when the 32-bit clock wraps.
    void flatForTest() { period_ = 0x40000000; nextFrame_ = clock_ + period_; haveFrame_ = false; }

    // Z80 bus callbacks (non-virtual; see the contract in docs/AY_IMPLEMENTATION.md 4.4). Defined inline below.
    uint8_t fetchOpcode(uint16_t address);
    uint8_t peek8(uint16_t address);
    void poke8(uint16_t address, uint8_t value);
    uint16_t peek16(uint16_t address);
    void poke16(uint16_t address, RegisterPair word);
    uint8_t inPort(uint16_t port);
    void outPort(uint16_t port, uint8_t value);
    void addressOnBus(uint16_t address, int32_t wstates);
    void interruptHandlingTime(int32_t wstates);
    bool isActiveINT();
    void execDone() {}

private:
    friend class Z80;
    void syncFrame();
    bool skipHalt(Word target);
    void aySelect(Byte reg, bool spectrum);
    void ayWrite(Byte value);
    void enterCpc();
    void outPortSlow(uint16_t port, uint8_t value);
    Word ringCount() const { return (head_ - tail_) & (kRingSize - 1); }

    Byte ram_[65536];
    AyWrite ring_[kRingSize];
    Word head_, tail_;
    Word clock_, frames_, nextFrame_, frameStart_, period_;
    Word beeperEdge_, beeperHigh_;
    bool haveFrame_, spectrum_, cpc_, beeper_, beeperActive_, fastForward_;
    Byte ayRegister_, cpcLatch_;
    Z80 cpu_;
};

inline uint8_t AyMachine::fetchOpcode(uint16_t address) {
    clock_ += 4;
    return ram_[address];
}

inline uint8_t AyMachine::peek8(uint16_t address) {
    clock_ += 3;
    return ram_[address];
}

inline void AyMachine::poke8(uint16_t address, uint8_t value) {
    ram_[address] = value;
    clock_ += 3;
}

inline uint16_t AyMachine::peek16(uint16_t address) {
    clock_ += 6;
    return static_cast<uint16_t>(ram_[address] | (ram_[static_cast<uint16_t>(address + 1)] << 8));
}

inline void AyMachine::poke16(uint16_t address, RegisterPair word) {
    ram_[address] = word.byte8.lo;
    ram_[static_cast<uint16_t>(address + 1)] = word.byte8.hi;
    clock_ += 6;
}

inline uint8_t AyMachine::inPort(uint16_t) {
    clock_ += 4;
    return 0xFF; // keyboard/EAR read: "other values break some beeper tunes"; AY registers are not readable
}

inline void AyMachine::outPort(uint16_t port, uint8_t value) {
    outPortSlow(port, value);
    clock_ += 4;
}

inline void AyMachine::addressOnBus(uint16_t, int32_t wstates) {
    clock_ += static_cast<Word>(wstates);
}

inline void AyMachine::interruptHandlingTime(int32_t wstates) {
    clock_ += static_cast<Word>(wstates);
}

inline bool AyMachine::isActiveINT() {
    syncFrame();
    return haveFrame_ && static_cast<Word>(clock_ - frameStart_) < kIntLength;
}

inline void AyMachine::syncFrame() {
    while (static_cast<SignedWord>(clock_ - nextFrame_) >= 0) {
        frameStart_ = nextFrame_;
        nextFrame_ += period_;
        haveFrame_ = true;
        ++frames_;
    }
}

#endif
