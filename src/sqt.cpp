#include "sqt.h"

// Adapted from the QL32-mod SQ-Tracker engine for the ER5 toolchain.
namespace {
const unsigned short NoteTable[96] = {
    0x0D5D, 0x0C9C, 0x0BE7, 0x0B3C, 0x0A9B, 0x0A02, 0x0973, 0x08EB, 0x086B, 0x07F2, 0x0780, 0x0714,
    0x06AE, 0x064E, 0x05F4, 0x059E, 0x054F, 0x0501, 0x04B9, 0x0475, 0x0435, 0x03F9, 0x03C0, 0x038A,
    0x0357, 0x0327, 0x02FA, 0x02CF, 0x02A7, 0x0281, 0x025D, 0x023B, 0x021B, 0x01FC, 0x01E0, 0x01C5,
    0x01AC, 0x0194, 0x017D, 0x0168, 0x0153, 0x0140, 0x012E, 0x011D, 0x010D, 0x00FE, 0x00F0, 0x00E2,
    0x00D6, 0x00CA, 0x00BE, 0x00B4, 0x00AA, 0x00A0, 0x0097, 0x008F, 0x0087, 0x007F, 0x0078, 0x0071,
    0x006B, 0x0065, 0x005F, 0x005A, 0x0055, 0x0050, 0x004C, 0x0047, 0x0043, 0x0040, 0x003C, 0x0039,
    0x0035, 0x0032, 0x0030, 0x002D, 0x002A, 0x0028, 0x0026, 0x0024, 0x0022, 0x0020, 0x001E, 0x001C,
    0x001B, 0x0019, 0x0018, 0x0016, 0x0015, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010, 0x000F, 0x000E,
};

unsigned rawWord(const Byte* data, unsigned offset) {
    return data[offset] | (unsigned(data[offset + 1]) << 8);
}
}

bool SqtModule::open(const Byte* data, unsigned size) {
    if (!data || size < 17 || size > 65536) return false;
    data_ = data;
    size_ = size;
    const unsigned samples = rawWord(data, 2), ornaments = rawWord(data, 4);
    const unsigned patterns = rawWord(data, 6), positions = rawWord(data, 8);
    const unsigned loop = rawWord(data, 10);
    if (samples < 10 || ornaments <= samples || patterns < ornaments ||
        positions <= patterns || loop < positions) return false;
    base_ = samples - 10;
    if (loop - base_ >= size) return false;
    unsigned maxPattern = 0;
    bool validLoop = false;
    unsigned pos = positions - base_;
    for (; pos < size && data[pos]; pos += 7) {
        if (size - pos < 8 || !data[pos+6]) return false;
        if (pos == loop - base_) validLoop = true;
        for (unsigned i = 0; i < 6; i += 2) {
            const unsigned n = data[pos+i] & 127;
            if (n > maxPattern) maxPattern = n;
        }
    }
    if (pos >= size || !validLoop || !maxPattern) return false;
    tableEnd_ = patterns - base_ + maxPattern * 2 + 2;
    if (tableEnd_ > size || rawWord(data, 12) != patterns + 2 + maxPattern * 2 ||
        (tableEnd_ & 1)) return false;
    for (unsigned o = 12; o < tableEnd_; o += 2) {
        const unsigned p = rawWord(data, o);
        if (p < base_ || p - base_ >= size) return false;
        if (o <= patterns - base_) {
            if (o + 2 >= tableEnd_) return false;
            const unsigned step = o <= ornaments - base_ ? 98 : 34;
            if (rawWord(data, o + 2) != p + step) return false;
        }
    }
    return true;
}

unsigned SqtModule::word(unsigned offset) const {
    if (offset < 2 || offset + 1 >= tableEnd_ || (offset & 1)) return 0;
    return rawWord(data_, offset) - base_;
}

SqtEngine::SqtEngine(const SqtModule& module) : m_(module), delay_(1), delayCounter_(1),
    lines_(1), noise_(0), envFine_(0), positions_(0), loops_(0), pendingShape_(-1) {
    const Channel blank = {0};
    fillArray(ch_, blank);
    positions_ = m_.positionsPointer();
}

void SqtEngine::startSample(Channel& c, unsigned n) {
    c.envelope = false;
    c.ornament = false;
    c.gliss = false;
    c.enabled = true;
    c.samplePtr = m_.word(n * 2 + m_.samplesPointer());
    c.pointInSample = c.samplePtr + 2;
    c.sampleTik = 32;
    c.mixNoise = true;
    c.mixTon = true;
}

void SqtEngine::startOrnament(Channel& c, unsigned n) {
    c.ornamentPtr = m_.word(n * 2 + m_.ornamentsPointer());
    c.pointInOrnament = c.ornamentPtr + 2;
    c.ornamentTik = 32;
    c.ornament = true;
}

// Parameter/effect command; a == 0 reproduces the original quirk of selecting an envelope.
void SqtEngine::command(Channel& c, unsigned& ptr, int a) {
    ++ptr;
    if (c.b6) {
        c.address = ptr + 1;
        c.b6 = false;
    }
    const Byte arg = m_.at(ptr);
    switch (a - 1) {
    case 0: if (c.b4) c.volume = arg & 15; break;
    case 1: if (c.b4) c.volume = (c.volume + arg) & 15; break;
    case 2: if (c.b4) for (unsigned i = 0; i < 3; ++i) ch_[i].volume = arg; break;
    case 3: if (c.b4) for (unsigned i = 0; i < 3; ++i) ch_[i].volume = (ch_[i].volume + arg) & 15; break;
    case 4:
        if (c.b4) {
            delayCounter_ = arg & 31;
            if (delayCounter_ == 0) delayCounter_ = 32;
            delay_ = delayCounter_;
        }
        break;
    case 5:
        if (c.b4) {
            delayCounter_ = (delayCounter_ + arg) & 31;
            if (delayCounter_ == 0) delayCounter_ = 32;
            delay_ = delayCounter_;
        }
        break;
    case 6: c.sliding = 0; c.gliss = true; c.slideStep = static_cast<short>(-arg); break;
    case 7: c.sliding = 0; c.gliss = true; c.slideStep = arg; break;
    default:
        c.envelope = true;
        pendingShape_ = (a - 1) & 15;
        envFine_ = arg;
        break;
    }
}

void SqtEngine::afterNote(Channel& c, unsigned& ptr) {
    const unsigned val = m_.at(ptr);
    if (val <= 0x7f) {
        command(c, ptr, static_cast<int>(val));
    } else {
        if (((val >> 1) & 31) != 0) startSample(c, (val >> 1) & 31);
        if (val & 64) {
            unsigned t = m_.at(ptr + 1) >> 4;
            if (val & 1) t |= 16;
            if (t != 0) startOrnament(c, t);
            ++ptr;
            if ((m_.at(ptr) & 15) != 0) command(c, ptr, m_.at(ptr) & 15);
        }
    }
    ++ptr;
}

void SqtEngine::repeatLast(Channel& c, unsigned& ptr) {
    ptr = c.ix27;
    c.b6 = false;
    if (m_.at(ptr) <= 0x7f) {
        ++ptr;
        afterNote(c, ptr);
    } else {
        startSample(c, m_.at(ptr) & 31);
    }
}

void SqtEngine::interpret(Channel& c) {
    unsigned ptr = 0;
    if (c.ix21 != 0) {
        --c.ix21;
        if (c.b7) repeatLast(c, ptr);
        return;
    }
    ptr = c.address;
    c.b6 = true;
    c.b7 = false;
    const unsigned val = m_.at(ptr);
    if (val <= 0x5f) {
        c.note = static_cast<Byte>(val);
        c.ix27 = ptr;
        ++ptr;
        afterNote(c, ptr);
        if (c.b6) c.address = ptr;
    } else if (val <= 0x6e) {
        command(c, ptr, static_cast<int>(val) - 0x60);
    } else if (val <= 0x7f) {
        c.mixNoise = false;
        c.mixTon = false;
        c.enabled = false;
        if (val != 0x6f) command(c, ptr, static_cast<int>(val) - 0x6f);
        else c.address = ptr + 1;
    } else if (val <= 0xbf) {
        c.address = ptr + 1;
        if (val <= 0x9f) {
            c.note = static_cast<Byte>((val & 16) == 0 ? c.note + (val & 15) : c.note - (val & 15));
        } else {
            c.ix21 = static_cast<Byte>(val & 15);
            if ((val & 16) == 0) return;
            if (c.ix21 != 0) c.b7 = true;
        }
        repeatLast(c, ptr);
    } else {
        c.address = ptr + 1;
        c.ix27 = ptr;
        startSample(c, val & 31);
    }
}

void SqtEngine::registersFor(Channel& c, Byte& mixer) {
    mixer = static_cast<Byte>(mixer << 1);
    if (!c.enabled) {
        c.amplitude = 0;
        return;
    }
    const unsigned b0 = m_.at(c.pointInSample);
    const unsigned b1 = m_.at(c.pointInSample + 1);
    c.amplitude = static_cast<Byte>(b0 & 15);
    if (c.amplitude != 0) {
        c.amplitude = static_cast<Byte>(c.amplitude - c.volume);
        if (static_cast<SignedByte>(c.amplitude) < 0) c.amplitude = 0;
    } else if (c.envelope) {
        c.amplitude = 16;
    }
    if (b1 & 32) {
        mixer |= 8;
        noise_ = static_cast<Byte>((b0 & 0xf0) >> 3);
        if (b1 & 0x80) ++noise_;
    }
    if (b1 & 64) mixer |= 1;
    Byte j = c.note;
    if (c.ornament) {
        j = static_cast<Byte>(j + m_.at(c.pointInOrnament));
        if (--c.ornamentTik == 0) {
            const bool noLoop = m_.at(c.ornamentPtr) == 32;
            c.ornamentTik = static_cast<SignedByte>(m_.at(noLoop ? c.samplePtr + 1 : c.ornamentPtr + 1));
            c.pointInOrnament = c.ornamentPtr + 2 + m_.at(noLoop ? c.samplePtr : c.ornamentPtr);
        } else {
            ++c.pointInOrnament;
        }
    }
    j = static_cast<Byte>(j + c.transpose);
    if (j > 0x5f) j = 0x5f;
    const unsigned detune = ((b1 & 15) << 8) + m_.at(c.pointInSample + 2);
    c.ton = static_cast<unsigned short>((b1 & 16) == 0 ? NoteTable[j] - detune : NoteTable[j] + detune);
    if (--c.sampleTik == 0) {
        c.sampleTik = static_cast<SignedByte>(m_.at(c.samplePtr + 1));
        if (m_.at(c.samplePtr) == 32) {
            c.enabled = false;
            c.ornament = false;
        }
        c.pointInSample = c.samplePtr + 2 + static_cast<unsigned>(m_.at(c.samplePtr)) * 3;
    } else {
        c.pointInSample += 3;
    }
    if (c.gliss) {
        c.ton = static_cast<unsigned short>(c.ton + c.sliding);
        c.sliding = static_cast<short>(c.sliding + c.slideStep);
    }
    c.ton &= 0xfff;
}

void SqtEngine::loadPosition(Channel& c, bool first) {
    if (m_.at(positions_) == 0) {
        positions_ = m_.loopPointer();
        ++loops_;
    }
    const Byte entry = m_.at(positions_);
    c.b4 = (entry & 0x80) != 0;
    const unsigned pattern = m_.word(static_cast<Byte>(entry * 2) + m_.patternsPointer());
    if (first) {
        lines_ = m_.at(pattern);
        c.address = pattern + 1;
    } else {
        c.address = pattern + 1;
    }
    ++positions_;
    const Byte vt = m_.at(positions_);
    c.volume = vt & 15;
    c.transpose = static_cast<SignedByte>((vt >> 4) < 9 ? (vt >> 4) : -((vt >> 4) - 9) - 1);
    ++positions_;
    c.ix21 = 0;
}

void SqtEngine::tick(Byte* r, bool& shapeWritten) {
    pendingShape_ = -1;
    if (--delayCounter_ == 0) {
        delayCounter_ = delay_;
        if (--lines_ == 0) {
            loadPosition(ch_[2], true);
            loadPosition(ch_[1], false);
            loadPosition(ch_[0], false);
            delay_ = m_.at(positions_);
            delayCounter_ = delay_;
            ++positions_;
        }
        interpret(ch_[2]);
        interpret(ch_[1]);
        interpret(ch_[0]);
    }
    Byte mixer = 0;
    registersFor(ch_[2], mixer);
    registersFor(ch_[1], mixer);
    registersFor(ch_[0], mixer);
    mixer = static_cast<Byte>((-(mixer + 1)) & 0x3f);
    for (unsigned i = 0; i < 3; ++i) {
        if (!ch_[i].mixNoise) mixer |= static_cast<Byte>(8 << i);
        if (!ch_[i].mixTon) mixer |= static_cast<Byte>(1 << i);
    }
    for (unsigned i = 0; i < 14; ++i) r[i] = 0;
    for (unsigned i = 0; i < 3; ++i) {
        r[i * 2] = static_cast<Byte>(ch_[i].ton & 0xff);
        r[i * 2 + 1] = static_cast<Byte>((ch_[i].ton >> 8) & 0x0f);
        r[8 + i] = ch_[i].amplitude;
    }
    r[6] = noise_;
    r[7] = mixer;
    r[11] = envFine_;
    shapeWritten = pendingShape_ >= 0;
    r[13] = shapeWritten ? static_cast<Byte>(pendingShape_) : 0;
}

SqtPlayer::SqtPlayer(const SqtModule& module, unsigned rate, volatile int* channels, const PsgPreferences& preferences)
    : engine_(module), rate_(rate), phase_(rate), lastShape_(0), channels_(channels) {
    ay_.configure(preferences, PsgSource(1773400), rate);
}

bool SqtPlayer::next(AudioSample& sample) {
    if (phase_ >= rate_) {
        phase_ -= rate_;
        Byte regs[14];
        bool shape = false;
        engine_.tick(regs, shape);
        if (engine_.loopCount()) return false;
        if (shape) lastShape_ = regs[13];
        else regs[13] = lastShape_;
        ay_.writeRegisters(regs, shape);
    }
    sample = ay_.renderSample();
    if (channels_)
        for (unsigned i = 0; i < 3; ++i) channels_[i] = ay_.channelLevel(i);
    phase_ += 50;
    return true;
}
