#ifndef NETBOOK_AY_MACHINE_H
#define NETBOOK_AY_MACHINE_H
// 64 KB ZXAYEMUL virtual machine on the shared Z80 core (third_party/z80cpp). Produces timestamped AY register
// writes; it does not synthesise audio and does not know about Ay38912. No allocation after construction.
// Behaviour follows the ZXAYEMUL description and Game Music Emu's Ay_Emu (behavioural reference, no code copied).
#include "ay_file.h"
#include "z80.h"

struct AyWrite {
    Word clock;   // CPU T-states since song start at the start of the OUT cycle (wraps; compare by difference)
    Word frame;   // number of frame interrupts raised before this write (0 = INIT period)
    Byte reg;     // 0..15 (the register-select latch & 0x0F)
    Byte value;
};

class AyMachine : private Z80operations {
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

private:
    virtual uint8_t fetchOpcode(uint16_t address);
    virtual uint8_t peek8(uint16_t address);
    virtual void poke8(uint16_t address, uint8_t value);
    virtual uint16_t peek16(uint16_t address);
    virtual void poke16(uint16_t address, RegisterPair word);
    virtual uint8_t inPort(uint16_t port);
    virtual void outPort(uint16_t port, uint8_t value);
    virtual void addressOnBus(uint16_t address, int32_t wstates);
    virtual void interruptHandlingTime(int32_t wstates);
    virtual bool isActiveINT();

    void syncFrame();
    bool skipHalt(Word target);
    void aySelect(Byte reg, bool spectrum);
    void ayWrite(Byte value);
    void enterCpc();
    Word ringCount() const { return (head_ - tail_) & (kRingSize - 1); }

    Byte ram_[65536];
    AyWrite ring_[kRingSize];
    Word head_, tail_;
    Word clock_, frames_, nextFrame_, frameStart_, period_;
    bool haveFrame_, spectrum_, cpc_, beeper_, fastForward_;
    Byte ayRegister_, cpcLatch_;
    Z80 cpu_;
};

#endif
