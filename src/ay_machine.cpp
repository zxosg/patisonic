#include "ay_machine.h"

AyMachine::AyMachine() : head_(0), tail_(0), clock_(0), frames_(0), nextFrame_(0), frameStart_(0), period_(0),
                         haveFrame_(false), spectrum_(false), cpc_(false), beeper_(false), fastForward_(true), ayRegister_(0),
                         cpcLatch_(0), cpu_(this) {
    for (Word i = 0; i < 65536; ++i)
        ram_[i] = 0;
}

AyStatus AyMachine::load(const AyFile& file, Word songIndex, Word* warnings) {
    Word dummy = 0;
    if (warnings == 0)
        warnings = &dummy;
    AySong song;
    AyStatus status = file.song(songIndex, song);
    if (status != kAyOk)
        return status;
    if (file.fileVersion() > 2)
        *warnings |= kAyWarnVersion;

    for (Word i = 0; i < 0x100; ++i)
        ram_[i] = 0xC9;                 // RST vectors return
    for (Word i = 0x100; i < 0x4000; ++i)
        ram_[i] = 0xFF;
    for (Word i = 0x4000; i < 65536; ++i)
        ram_[i] = 0x00;

    Word init = song.init;
    AyBlockIter it;
    file.firstBlock(song, it);
    AyBlock block;
    bool first = true;
    while (file.nextBlock(it, block, warnings)) {
        if (first) {
            if (init == 0)
                init = block.address;
            first = false;
        }
        for (Word i = 0; i < block.length; ++i)
            ram_[block.address + i] = block.data[i];
    }

    static const Byte passive[] = {0xF3, 0xCD, 0, 0, 0xED, 0x5E, 0xFB, 0x76, 0x18, 0xFA};
    static const Byte active[] = {0xF3, 0xCD, 0, 0, 0xED, 0x56, 0xFB, 0x76, 0xCD, 0, 0, 0x18, 0xF7};
    if (song.play != 0) {
        for (Word i = 0; i < sizeof active; ++i)
            ram_[i] = active[i];
        ram_[9] = static_cast<Byte>(song.play);
        ram_[10] = static_cast<Byte>(song.play >> 8);
    } else {
        for (Word i = 0; i < sizeof passive; ++i)
            ram_[i] = passive[i];
    }
    ram_[2] = static_cast<Byte>(init);
    ram_[3] = static_cast<Byte>(init >> 8);
    ram_[0x38] = 0xFB;                  // EI, followed by the RET fill

    head_ = tail_ = 0;
    clock_ = frames_ = frameStart_ = 0;
    haveFrame_ = false;
    spectrum_ = cpc_ = beeper_ = false;
    ayRegister_ = cpcLatch_ = 0;
    period_ = kSpectrumCpuHz / kFramesPerSecond;
    nextFrame_ = period_;

    cpu_.reset();
    uint16_t hiLo = static_cast<uint16_t>((Word(song.hiReg) << 8) | song.loReg);
    cpu_.setRegAF(hiLo);
    cpu_.setRegBC(hiLo);
    cpu_.setRegDE(hiLo);
    cpu_.setRegHL(hiLo);
    cpu_.setRegAFx(hiLo);
    cpu_.setRegBCx(hiLo);
    cpu_.setRegDEx(hiLo);
    cpu_.setRegHLx(hiLo);
    cpu_.setRegIX(hiLo);
    cpu_.setRegIY(hiLo);
    cpu_.setRegSP(static_cast<uint16_t>(song.sp));
    cpu_.setRegPC(0);
    return kAyOk;
}

void AyMachine::syncFrame() {
    while (static_cast<SignedWord>(clock_ - nextFrame_) >= 0) {
        frameStart_ = nextFrame_;
        nextFrame_ += period_;
        haveFrame_ = true;
        ++frames_;
    }
}

bool AyMachine::runUntil(Word target) {
    while (static_cast<SignedWord>(target - clock_) > 0) {
        if (ringFull())
            return false;
        if (fastForward_ && cpu_.isHalted() && skipHalt(target))
            continue;
        cpu_.execute();
        syncFrame();
    }
    return true;
}

bool AyMachine::skipHalt(Word target) {
    syncFrame();
    if (haveFrame_ && static_cast<Word>(clock_ - frameStart_) < kIntLength)
        return false;                                  // INT may be taken now: execute normally
    // Stop one NOP before the boundary so the instruction that crosses it is executed (and samples INT) normally.
    SignedWord toBoundary = static_cast<SignedWord>(nextFrame_ - clock_);
    SignedWord toTarget = static_cast<SignedWord>(target - clock_);
    SignedWord steps = (toBoundary - 1) >> 2;
    SignedWord limit = (toTarget + 3) >> 2;
    if (limit < steps)
        steps = limit;
    if (steps <= 0)
        return false;
    clock_ += static_cast<Word>(steps) << 2;
    Byte r = cpu_.getRegR();
    cpu_.setRegR(static_cast<uint8_t>((r & 0x80) | ((r + steps) & 0x7F)));
    return true;
}

bool AyMachine::popWrite(AyWrite& out) {
    if (head_ == tail_)
        return false;
    out = ring_[tail_];
    tail_ = (tail_ + 1) & (kRingSize - 1);
    return true;
}

void AyMachine::enterCpc() {
    if (!cpc_) {
        cpc_ = true;
        period_ = kCpcCpuHz / kFramesPerSecond;
    }
}

void AyMachine::ayWrite(Byte value) {
    AyWrite& w = ring_[head_];
    w.clock = clock_;
    w.frame = frames_;
    w.reg = ayRegister_;
    w.value = value;
    head_ = (head_ + 1) & (kRingSize - 1);
}

uint8_t AyMachine::fetchOpcode(uint16_t address) {
    uint8_t v = ram_[address];
    clock_ += 4;
    return v;
}

uint8_t AyMachine::peek8(uint16_t address) {
    uint8_t v = ram_[address];
    clock_ += 3;
    return v;
}

void AyMachine::poke8(uint16_t address, uint8_t value) {
    ram_[address] = value;
    clock_ += 3;
}

uint16_t AyMachine::peek16(uint16_t address) {
    uint8_t lo = peek8(address);
    uint8_t hi = peek8(static_cast<uint16_t>(address + 1));
    return static_cast<uint16_t>((hi << 8) | lo);
}

void AyMachine::poke16(uint16_t address, RegisterPair word) {
    poke8(address, word.byte8.lo);
    poke8(static_cast<uint16_t>(address + 1), word.byte8.hi);
}

uint8_t AyMachine::inPort(uint16_t) {
    clock_ += 4;
    return 0xFF; // keyboard/EAR read: "other values break some beeper tunes"; AY registers are not readable
}

void AyMachine::outPort(uint16_t port, uint8_t value) {
    if ((port & 0xFF) == 0xFE && !cpc_) {
        Byte bit = value & 0x10;
        if (bit != (beeper_ ? 0x10 : 0)) {
            beeper_ = bit != 0;
            spectrum_ = true;
        }
    } else {
        if (!cpc_) {
            Word masked = port & 0xFEFF;
            if (masked == 0xFEFD) {
                spectrum_ = true;
                ayRegister_ = value & 0x0F;
            } else if (masked == 0xBEFD) {
                spectrum_ = true;
                ayWrite(value);
            }
        }
        if (!spectrum_) {
            switch (port >> 8) {
            case 0xF6:
                if ((value & 0xC0) == 0xC0) {
                    ayRegister_ = cpcLatch_ & 0x0F;
                    enterCpc();
                } else if ((value & 0xC0) == 0x80) {
                    ayWrite(cpcLatch_);
                    enterCpc();
                }
                break;
            case 0xF4:
                cpcLatch_ = value;
                enterCpc();
                break;
            default:
                break;
            }
        }
    }
    clock_ += 4;
}

void AyMachine::addressOnBus(uint16_t, int32_t wstates) {
    clock_ += static_cast<Word>(wstates);
}

void AyMachine::interruptHandlingTime(int32_t wstates) {
    clock_ += static_cast<Word>(wstates);
}

bool AyMachine::isActiveINT() {
    syncFrame();
    return haveFrame_ && static_cast<Word>(clock_ - frameStart_) < kIntLength;
}
