#include "pt3.h"

// Adapted from QL32-mod/src/music/pt3.cpp.
namespace {
bool matches(const Byte* data, const char* text) {
    while (*text) {
        if (*data++ != Byte(*text++))
            return false;
    }
    return true;
}
}

bool Pt3Module::parse(const Byte* bytes, unsigned size) {
    if (!bytes || size < 0x100 || size > MaximumBytes)
        return false;
    const bool pro = matches(bytes, "ProTracker 3.");
    if (!pro && !matches(bytes, "Vortex Tracker II"))
        return false;
    bytes_ = bytes;
    size_ = size;
    const Byte version = bytes[13];
    version_ = pro && version >= '0' && version <= '9' ? version - '0' : 6;
    return positionCount() != 0 && loopPosition() < positionCount() &&
           0xc9 + positionCount() <= size && patternsPointer() + 6 <= size;
}

unsigned short Pt3Module::notePeriod(unsigned note) const {
    if (note > 95) note = 95;
    const bool old = version_ <= 3;
    switch (toneTable()) {
    case 0: return old ? pt3_tables::NotePt33[note] : pt3_tables::NotePt34[note];
    case 1: return pt3_tables::NoteSt[note];
    case 2: return old ? pt3_tables::NoteAsm33[note] : pt3_tables::NoteAsm34[note];
    default: return old ? pt3_tables::NoteReal33[note] : pt3_tables::NoteReal34[note];
    }
}

Pt3Engine::Pt3Engine(const Pt3Module& module) : module_(module), delay_(module.initialDelay()),
    delayCounter_(1), position_(0), noiseBase_(0), addToNoise_(0), envBase_(0),
    envSlide_(0), envSlideAdd_(0), envDelay_(0), curEnvDelay_(0),
    pendingShape_(-1), loops_(0), failed_(false) {
    Channel blank = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, 1, 1,
                     false, false, false, 0, 0, 0, 0, 0, 0,
                     0, 0, 0, 0, 0, 0, 0, 0, 0};
    for (unsigned i = 0; i < 3; ++i)
        ch_[i] = blank;
    loadPosition();
    for (unsigned i = 0; i < 3; ++i) {
        Channel& c = ch_[i];
        selectOrnament(c, 0);
        selectSample(c, 1);
        c.volume = 15;
        c.skipCounter = 1;
        c.notesToSkip = 1;
    }
}

void Pt3Engine::loadPosition() {
    const unsigned pattern = static_cast<unsigned>(module_.positionPattern(position_)) * 2;
    const unsigned table = module_.patternsPointer() + pattern;
    for (unsigned i = 0; i < 3; ++i) ch_[i].address = module_.word(table + i * 2);
}

void Pt3Engine::selectSample(Channel& c, unsigned n) {
    const unsigned p = module_.samplePointer(n);
    c.sampleLoop = module_.at(p);
    c.sampleLength = module_.at(p + 1);
    c.samplePtr = p + 2;
}

void Pt3Engine::selectOrnament(Channel& c, unsigned n) {
    const unsigned p = module_.ornamentPointer(n);
    c.ornamentLoop = module_.at(p);
    c.ornamentLength = module_.at(p + 1);
    c.ornamentPtr = p + 2;
}

void Pt3Engine::resetNote(Channel& c) {
    c.samplePos = 0;
    c.amplitudeSliding = 0;
    c.noiseSliding = 0;
    c.envelopeSliding = 0;
    c.ornamentPos = 0;
    c.tonSlideCount = 0;
    c.tonSliding = 0;
    c.tonAccumulator = 0;
    c.currentOnOff = 0;
}

void Pt3Engine::startEnvelope(Channel& c, unsigned shape) {
    pendingShape_ = static_cast<int>(shape);
    envBase_ = static_cast<unsigned short>((module_.at(c.address + 1) << 8) | module_.at(c.address + 2));
    c.address += 2;
    c.envelopeEnabled = true;
    envSlide_ = 0;
    curEnvDelay_ = 0;
}


void Pt3Engine::interpret(Channel& c) {
    const unsigned previousNote = c.note;
    const int previousSliding = c.tonSliding;
    unsigned order[10];
    unsigned counter = 0;
    bool quit = false;
    do {
        if (c.address >= module_.size()) {
            failed_ = true;
            return;
        }
        const unsigned v = module_.at(c.address);
        if (v >= 0xf0) {
            selectOrnament(c, v - 0xf0);
            ++c.address;
            selectSample(c, module_.at(c.address) / 2);
            c.envelopeEnabled = false;
            c.ornamentPos = 0;
        } else if (v >= 0xd1 && v <= 0xef) {
            selectSample(c, v - 0xd0);
        } else if (v == 0xd0) {
            quit = true;
        } else if (v >= 0xc1) {
            c.volume = v - 0xc0;
        } else if (v == 0xc0) {
            resetNote(c);
            c.enabled = false;
            quit = true;
        } else if (v >= 0xb2) {
            startEnvelope(c, v - 0xb1);
            c.ornamentPos = 0;
        } else if (v == 0xb1) {
            ++c.address;
            c.notesToSkip = module_.at(c.address);
        } else if (v == 0xb0) {
            c.envelopeEnabled = false;
            c.ornamentPos = 0;
        } else if (v >= 0x50) {
            c.note = v - 0x50;
            resetNote(c);
            c.enabled = true;
            quit = true;
        } else if (v >= 0x40) {
            selectOrnament(c, v - 0x40);
            c.ornamentPos = 0;
        } else if (v >= 0x20) {
            noiseBase_ = v - 0x20;
        } else if (v >= 0x10) {
            if (v == 0x10) {
                c.envelopeEnabled = false;
            } else {
                startEnvelope(c, v - 0x10);
            }
            ++c.address;
            selectSample(c, module_.at(c.address) / 2);
            c.ornamentPos = 0;
        } else if (v == 1 || v == 2 || v == 3 || v == 4 || v == 5 || v == 8 || v == 9) {
            if (counter < sizeof(order) / sizeof(order[0])) order[counter++] = v;
        }
        ++c.address;
    } while (!quit);

    while (counter > 0) {
        switch (order[--counter]) {
        case 1:
            c.tonSlideDelay = module_.at(c.address);
            c.tonSlideCount = c.tonSlideDelay;
            c.tonSlideStep = static_cast<Pcm16>(module_.word(c.address + 1));
            c.address += 3;
            c.simpleGliss = true;
            c.currentOnOff = 0;
            if (c.tonSlideCount == 0 && module_.version() >= 7) c.tonSlideCount = 1;
            break;
        case 2: {
            c.simpleGliss = false;
            c.currentOnOff = 0;
            c.tonSlideDelay = module_.at(c.address);
            c.tonSlideCount = c.tonSlideDelay;
            c.address += 3;
            const int raw = static_cast<Pcm16>(module_.word(c.address));
            c.tonSlideStep = raw < 0 ? -raw : raw;
            c.address += 2;
            c.tonDelta = static_cast<int>(module_.notePeriod(c.note)) - static_cast<int>(module_.notePeriod(previousNote));
            c.slideToNote = c.note;
            c.note = previousNote;
            if (module_.version() >= 6) c.tonSliding = previousSliding;
            if (c.tonDelta - c.tonSliding < 0) c.tonSlideStep = -c.tonSlideStep;
            break;
        }
        case 3:
            c.samplePos = module_.at(c.address++);
            break;
        case 4:
            c.ornamentPos = module_.at(c.address++);
            break;
        case 5:
            c.onOffDelay = module_.at(c.address++);
            c.offOnDelay = module_.at(c.address++);
            c.currentOnOff = c.onOffDelay;
            c.tonSlideCount = 0;
            c.tonSliding = 0;
            break;
        case 8:
            envDelay_ = module_.at(c.address);
            curEnvDelay_ = envDelay_;
            envSlideAdd_ = static_cast<Pcm16>(module_.word(c.address + 1));
            c.address += 3;
            break;
        case 9:
            delay_ = module_.at(c.address++);
            break;
        default: break;
        }
    }
    c.skipCounter = c.notesToSkip;
}

void Pt3Engine::changeRegisters(Channel& c, Byte& addToEnv, Byte& mixer) {
    if (c.enabled) {
        const unsigned entry = c.samplePtr + static_cast<unsigned>(c.samplePos) * 4;
        const unsigned b0 = module_.at(entry);
        const unsigned b1 = module_.at(entry + 1);
        int tone = module_.word(entry + 2) + c.tonAccumulator;
        if (b1 & 0x40) c.tonAccumulator = tone;
        int j = static_cast<int>(c.note) + static_cast<SignedByte>(module_.at(c.ornamentPtr + c.ornamentPos));
        if (j < 0) j = 0;
        if (j > 95) j = 95;
        tone = (tone + c.tonSliding + module_.notePeriod(static_cast<unsigned>(j))) & 0xfff;
        c.tone = tone;
        if (c.tonSlideCount > 0 && --c.tonSlideCount == 0) {
            c.tonSliding += c.tonSlideStep;
            c.tonSlideCount = c.tonSlideDelay;
            if (!c.simpleGliss &&
                ((c.tonSlideStep < 0 && c.tonSliding <= c.tonDelta) ||
                 (c.tonSlideStep >= 0 && c.tonSliding >= c.tonDelta))) {
                c.note = c.slideToNote;
                c.tonSlideCount = 0;
                c.tonSliding = 0;
            }
        }
        int amp = static_cast<int>(b1 & 15);
        if (b0 & 0x80) {
            if (b0 & 0x40) {
                if (c.amplitudeSliding < 15) ++c.amplitudeSliding;
            } else if (c.amplitudeSliding > -15) {
                --c.amplitudeSliding;
            }
        }
        amp += c.amplitudeSliding;
        if (amp < 0) amp = 0;
        if (amp > 15) amp = 15;
        const Byte* table = module_.version() <= 4 ? pt3_tables::VolumeOld : pt3_tables::VolumeNew;
        amp = table[(c.volume & 15) * 16 + amp];
        if (!(b0 & 1) && c.envelopeEnabled) amp |= 16;
        c.amplitude = amp;
        if (b1 & 0x80) {
            Byte e = static_cast<Byte>(((b0 & 0x20) ? ((b0 >> 1) | 0xf0) : ((b0 >> 1) & 0x0f)) + c.envelopeSliding);
            if (b1 & 0x20) c.envelopeSliding = e;
            addToEnv = static_cast<Byte>(addToEnv + e);
        } else {
            addToNoise_ = static_cast<Byte>((b0 >> 1) + c.noiseSliding);
            if (b1 & 0x20) c.noiseSliding = static_cast<Byte>(addToNoise_);
        }
        mixer = static_cast<Byte>(((b1 >> 1) & 0x48) | mixer);
        if (++c.samplePos >= c.sampleLength) c.samplePos = c.sampleLoop;
        if (++c.ornamentPos >= c.ornamentLength) c.ornamentPos = c.ornamentLoop;
    } else {
        c.amplitude = 0;
    }
    mixer >>= 1;
    if (c.currentOnOff > 0 && --c.currentOnOff == 0) {
        c.enabled = !c.enabled;
        c.currentOnOff = c.enabled ? c.onOffDelay : c.offOnDelay;
    }
}

void Pt3Engine::tick(Byte* r, bool& shapeWritten) {
    pendingShape_ = -1;
    if (--delayCounter_ == 0) {
        if (--ch_[0].skipCounter == 0) {
            if (module_.at(ch_[0].address) == 0) {
                if (++position_ >= module_.positionCount()) {
                    position_ = module_.loopPosition();
                    ++loops_;
                }
                loadPosition();
                noiseBase_ = 0;
            }
            interpret(ch_[0]);
        }
        if (--ch_[1].skipCounter == 0) interpret(ch_[1]);
        if (--ch_[2].skipCounter == 0) interpret(ch_[2]);
        delayCounter_ = delay_ ? delay_ : 256;
    }
    Byte addToEnv = 0, mixer = 0;
    for (unsigned i = 0; i < 3; ++i) changeRegisters(ch_[i], addToEnv, mixer);
    for (unsigned i = 0; i < 3; ++i) {
        r[i * 2] = static_cast<Byte>(ch_[i].tone & 0xff);
        r[i * 2 + 1] = static_cast<Byte>((ch_[i].tone >> 8) & 0x0f);
        r[8 + i] = static_cast<Byte>(ch_[i].amplitude);
    }
    r[6] = static_cast<Byte>((noiseBase_ + addToNoise_) & 31);
    r[7] = mixer;
    const unsigned short env = static_cast<unsigned short>(envBase_ + static_cast<SignedByte>(addToEnv) + envSlide_);
    r[11] = static_cast<Byte>(env & 0xff);
    r[12] = static_cast<Byte>(env >> 8);
    shapeWritten = pendingShape_ >= 0;
    r[13] = shapeWritten ? static_cast<Byte>(pendingShape_) : 0;
    if (curEnvDelay_ > 0 && --curEnvDelay_ == 0) {
        curEnvDelay_ = envDelay_;
        envSlide_ += envSlideAdd_;
    }
}

Pt3Player::Pt3Player(const Pt3Module& module, unsigned sampleRate,
                     volatile int* channelLevels, const PsgPreferences& preferences)
    : engine_(module), sampleRate_(sampleRate), accumulator_(0),
      primed_(false), playing_(true), lastShape_(0), channelLevels_(channelLevels) {
    ay_.configure(preferences, PsgSource(1773400), sampleRate_);
}

bool Pt3Player::next(AudioSample& sample) {
    if (!playing_)
        return false;
    if (!primed_ || accumulator_ >= sampleRate_) {
        if (primed_)
            accumulator_ -= sampleRate_;
        primed_ = true;
        bool shape = false;
        Byte regs[14];
        engine_.tick(regs, shape);
        if (engine_.failed() || engine_.loopCount() != 0) {
            playing_ = false;
            return false;
        }
        if (shape)
            lastShape_ = regs[13];
        else
            regs[13] = lastShape_;
        ay_.writeRegisters(regs, shape);
    }
    sample = ay_.renderSample();
    if (channelLevels_)
        for (unsigned voice = 0; voice < 3; ++voice)
            channelLevels_[voice] = ay_.channelLevel(voice);
    accumulator_ += 50;
    return true;
}
