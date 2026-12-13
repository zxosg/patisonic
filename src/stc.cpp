#include "stc.h"
#include "pt3.h"

// Compiled Sound Tracker v1.x format. Reference: ZXTune's
// soundtracker_compiled.cpp format description and Sound Tracker renderer.
namespace {
unsigned word(const Byte* data) {
    return data[0] | (unsigned(data[1]) << 8);
}
}

bool StcPlayer::open(const Byte* data, unsigned size, unsigned rate, volatile int* channels, const PsgPreferences& preferences) {
    if (!data || size < 128 || size > 65535 || !data[0] || !rate) return false;
    const unsigned positions = word(data + 1);
    const unsigned ornaments = word(data + 3);
    const unsigned patterns = word(data + 5);
    if (positions < 27 || positions >= ornaments || ornaments > patterns || patterns >= size)
        return false;
    const unsigned count = unsigned(data[positions]) + 1;
    if (1 + 2 * count > ornaments - positions) return false;

    fillArray(samples_, static_cast<const Byte*>(0));
    fillArray(ornaments_, static_cast<const Byte*>(0));
    fillArray(patterns_, static_cast<const Byte*>(0));
    for (unsigned offset = 27; offset + 99 <= positions; offset += 99)
        if (data[offset] < 16) samples_[data[offset]] = data + offset;
    for (unsigned offset = ornaments; offset + 33 <= patterns; offset += 33)
        if (data[offset] < 16) ornaments_[data[offset]] = data + offset;
    unsigned streamStart = size;
    for (unsigned offset = patterns; offset + 7 <= streamStart; offset += 7) {
        const unsigned id = data[offset];
        if (!id || id > 32) break;
        for (unsigned voice = 0; voice < 3; ++voice) {
            const unsigned start = word(data + offset + 1 + 2 * voice);
            if (start < offset + 7 || start >= size) return false;
            if (start < streamStart) streamStart = start;
        }
        patterns_[id] = data + offset;
    }
    for (unsigned pos = 0; pos < count; ++pos) {
        const unsigned id = data[positions + 1 + 2 * pos];
        if (!id || id > 32 || !patterns_[id]) return false;
    }
    const Voice initial = {0};
    fillArray(voices_, initial);
    data_ = data;
    size_ = size;
    positions_ = positions;
    count_ = count;
    channels_ = channels;
    rate_ = phase_ = rate;
    order_ = row_ = hold_ = 0;
    shape_ = envelopePeriod_ = 0;
    failed_ = shapeWritten_ = false;
    ay_.configure(preferences, PsgSource(1773400), rate);
    return loadPattern();
}

bool StcPlayer::loadPattern() {
    if (order_ >= count_) return false;
    const Byte* position = data_ + positions_ + 1 + 2 * order_;
    const Byte* pattern = patterns_[position[0]];
    transpose_ = static_cast<SignedByte>(position[1]);
    row_ = 0;
    for (unsigned i = 0; i < 3; ++i) {
        voices_[i].cursor = word(pattern + 1 + 2 * i);
        voices_[i].interval = voices_[i].skip = 0;
    }
    return true;
}

bool StcPlayer::readRow() {
    for (;;) {
        const Voice& first = voices_[0];
        if (row_ < 64 && (first.skip || (first.cursor < size_ && data_[first.cursor] != 255)))
            break;
        ++order_;
        if (!loadPattern()) return false;
    }
    for (unsigned i = 0; i < 3; ++i) {
        Voice& v = voices_[i];
        if (v.skip) {
            --v.skip;
            continue;
        }
        bool done = false;
        for (unsigned commands = 0; commands < 256 && v.cursor < size_; ++commands) {
            const unsigned cmd = data_[v.cursor++];
            if (cmd <= 0x5f) {
                v.note = cmd;
                v.step = 0;
                v.left = 32;
                done = true;
            } else if (cmd <= 0x6f) {
                v.sample = cmd - 0x60;
            } else if (cmd <= 0x7f) {
                v.ornament = cmd - 0x70;
                v.envelope = false;
            } else if (cmd == 0x80 || cmd == 0x81) {
                if (cmd == 0x80) v.left = 0;
                done = true;
            } else if (cmd <= 0x8e) {
                v.ornament = 0;
                v.envelope = cmd != 0x82;
                if (v.envelope) {
                    if (v.cursor >= size_) break;
                    shape_ = Byte(cmd - 0x80);
                    envelopePeriod_ = data_[v.cursor++];
                    shapeWritten_ = true;
                }
            } else {
                v.interval = (cmd - 0xa1) & 255;
            }
            if (done) break;
        }
        if (!done) {
            failed_ = true;
            return false;
        }
        v.skip = v.interval;
    }
    ++row_;
    return true;
}

bool StcPlayer::tick() {
    shapeWritten_ = false;
    if (!hold_) {
        if (!readRow()) return false;
        hold_ = data_[0];
    }
    --hold_;
    Byte regs[14] = {0};
    regs[11] = envelopePeriod_;
    regs[13] = shape_;
    for (unsigned i = 0; i < 3; ++i) {
        Voice& v = voices_[i];
        const Byte* sample = samples_[v.sample];
        if (!sample || !v.left) {
            regs[7] |= 9 << i;
            continue;
        }
        const Byte* step = sample + 1 + 3 * v.step;
        const Byte* ornament = ornaments_[v.ornament];
        int note = int(v.note) + transpose_;
        if (ornament) note += static_cast<SignedByte>(ornament[1 + v.step]);
        if (note < 0) note = 0;
        if (note > 95) note = 95;
        const int offset = ((step[0] & 240) << 4) + step[2];
        const unsigned tone = (int(pt3_tables::NoteSt[note]) + ((step[1] & 32) ? offset : -offset)) & 4095;
        regs[2 * i] = Byte(tone);
        regs[2 * i + 1] = Byte(tone >> 8);
        regs[8 + i] = (step[0] & 15) | (v.envelope ? 16 : 0);
        if (step[1] & 64) regs[7] |= 1 << i;
        if (step[1] & 128) regs[7] |= 8 << i;
        else regs[6] = step[1] & 31;
        v.step = (v.step + 1) & 31;
        if (!--v.left && sample[97] && sample[97] < 32) {
            v.step = sample[97];
            unsigned length = unsigned(sample[98]) + 1;
            v.left = length < 32 - v.step ? length : 32 - v.step;
        }
    }
    ay_.writeRegisters(regs, shapeWritten_);
    return true;
}

bool StcPlayer::next(AudioSample& sample) {
    if (phase_ >= rate_) {
        phase_ -= rate_;
        if (!tick()) return false;
    }
    sample = ay_.renderSample();
    if (channels_)
        for (unsigned i = 0; i < 3; ++i) channels_[i] = ay_.channelLevel(i);
    phase_ += 50;
    return true;
}
