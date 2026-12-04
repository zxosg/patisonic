#include "mod.h"
const unsigned ModPlayer::MaximumFileBytes;

// Adapted from QL32-mod/src/music/mod.cpp.
namespace {
const unsigned HeaderBytes = 1084;
const unsigned PatternBytes = 1024;
const unsigned FractionBits = 12;
const Word SampleUnit = 1u << FractionBits;
const unsigned short FineTune[16] = {
    4096, 4126, 4156, 4186, 4216, 4247, 4277, 4308,
    3866, 3894, 3922, 3951, 3979, 4008, 4037, 4067
};

unsigned bigEndianWord(const Byte* bytes) {
    return (unsigned(bytes[0]) << 8) | bytes[1];
}

unsigned instrumentNumber(const Byte* event) {
    return (event[0] & 0xf0) | (event[2] >> 4);
}

unsigned limit(unsigned value, unsigned ceiling) {
    return value < ceiling ? value : ceiling;
}

// Signed PCM sample loops almost always wrap by less than one loop length.
Word wrapPosition(Word offset, Word length) {
    if (offset >= length)
        offset -= divideWide(offset, length) * length;
    return offset;
}
}

bool ModPlayer::open(const Byte* file, unsigned size, unsigned sampleRate) {
    active_ = false;
    if (!file || size < HeaderBytes || size > MaximumFileBytes ||
            sampleRate < 8000 || sampleRate > 48000 ||
            file[1080] != 'M' || file[1081] != '.' ||
            file[1082] != 'K' || file[1083] != '.')
        return false;

    const unsigned orders = file[950];
    if (!orders || orders > 128)
        return false;
    unsigned lastPattern = 0;
    for (unsigned i = 0; i < orders; ++i) {
        if (file[952 + i] > lastPattern)
            lastPattern = file[952 + i];
    }
    if (lastPattern >= 128)
        return false;

    unsigned sampleOffset = HeaderBytes + (lastPattern + 1) * PatternBytes;
    if (sampleOffset > size)
        return false;
    for (unsigned i = HeaderBytes; i < sampleOffset; i += 4) {
        const Byte* event = file + i;
        const unsigned period = ((event[0] & 15) << 8) | event[1];
        if (instrumentNumber(event) > 31 || (period && period < 28))
            return false;
    }

    for (unsigned i = 0; i < 31; ++i) {
        const Byte* header = file + 20 + i * 30;
        Instrument& instrument = instruments_[i];
        instrument.offset = sampleOffset;
        instrument.length = 2 * bigEndianWord(header + 22);
        instrument.fineTune = header[24] & 15;
        instrument.volume = Byte(limit(header[25], 64));
        instrument.loopStart = 2 * bigEndianWord(header + 26);
        instrument.loopLength = 2 * bigEndianWord(header + 28);
        if (instrument.loopLength <= 2)
            instrument.loopLength = 0;
        if (instrument.length > size - sampleOffset ||
                (instrument.loopLength &&
                 instrument.loopStart + instrument.loopLength > instrument.length))
            return false;
        sampleOffset += instrument.length;
    }

    for (unsigned i = 0; i < 4; ++i) {
        Voice& voice = voices_[i];
        const Voice blank = {0};
        voice = blank;
        voice.playing = 0;
        voice.position = 0;
        voice.step = 0;
        voice.volume = 0;
    }
    file_ = file;
    sampleRate_ = sampleRate;
    tickSamplesLeft_ = divideWide(sampleRate_, 50);
    order_ = row_ = tick_ = pendingTempo_ = 0;
    speed_ = 6;
    tempo_ = 125;
    active_ = true;
    startRow();
    return true;
}

void ModPlayer::updateStep(Voice& voice, unsigned period) {
    if (voice.playing && period)
        voice.step = divideWide(Wide(3546895) * FineTune[voice.playing->fineTune],
                                period * sampleRate_);
}

void ModPlayer::applyTickEffects() {
    static const unsigned short semitone[16] = {
        4096,3866,3649,3444,3251,3069,2896,2734,
        2580,2435,2299,2170,2048,1933,1825,1722
    };
    static const Byte sine[32] = {
        0,24,49,74,97,120,141,161,180,197,212,224,235,244,250,253,
        255,253,250,244,235,224,212,197,180,161,141,120,97,74,49,24
    };
    for (unsigned i = 0; i < 4; ++i) {
        Voice& v = voices_[i];
        const unsigned p = v.parameter;
        if (v.effect == 0xA || v.effect == 5 || v.effect == 6) {
            const int volume = int(v.volume) + ((p >> 4) ? int(p >> 4) : -int(p & 15));
            v.volume = Byte(volume < 0 ? 0 : limit(unsigned(volume), 64));
        }
        if (!v.period) continue;
        if (v.effect == 1)
            v.period = v.period > 113 + p ? v.period - p : (v.period < 113 ? v.period : 113);
        else if (v.effect == 2 && v.period < 856)
            v.period = limit(v.period + p, 856);
        else if ((v.effect == 3 || v.effect == 5) && v.target) {
            if (v.period < v.target) v.period = limit(v.period + v.portamento, v.target);
            else if (v.period > v.target)
                v.period -= limit(v.period - v.target, v.portamento);
        }
        unsigned period = v.period;
        if (!v.effect && p) {
            const unsigned phase = tick_ % 3;
            const unsigned note = phase == 1 ? p >> 4 : phase == 2 ? p & 15 : 0;
            period = (period * semitone[note] + 2048) >> 12;
        } else if (v.effect == 4 || v.effect == 6) {
            const unsigned offset = (sine[v.vibratoPhase & 31] * (v.vibrato & 15)) >> 7;
            period = v.vibratoPhase & 32 ? period - limit(offset, period - 1) : period + offset;
            v.vibratoPhase = (v.vibratoPhase + (v.vibrato >> 4)) & 63;
        }
        updateStep(v, period);
    }
}

void ModPlayer::startRow() {
    if (order_ >= file_[950]) {
        active_ = false;
        return;
    }
    const Byte* event = file_ + HeaderBytes + file_[952 + order_] * PatternBytes + row_ * 16;
    nextOrder_ = order_;
    nextRow_ = row_ + 1;
    if (nextRow_ == 64) {
        ++nextOrder_;
        nextRow_ = 0;
    }

    int jumpOrder = -1;
    int breakRow = -1;
    for (unsigned i = 0; i < 4; ++i, event += 4) {
        Voice& voice = voices_[i];
        const unsigned instrument = instrumentNumber(event);
        const unsigned period = ((event[0] & 15) << 8) | event[1];
        const unsigned effect = event[2] & 15;
        const unsigned parameter = event[3];
        voice.effect = effect;
        voice.parameter = parameter;
        if (effect == 3 && parameter) voice.portamento = parameter;
        if (effect == 4) {
            if (parameter & 0xF0) voice.vibrato = (voice.vibrato & 15) | (parameter & 0xF0);
            if (parameter & 15) voice.vibrato = (voice.vibrato & 0xF0) | (parameter & 15);
        }
        if (instrument) {
            voice.selected = &instruments_[instrument - 1];
            voice.volume = voice.selected->volume;
        }
        if (period && (effect == 3 || effect == 5))
            voice.target = period;
        else if (period && voice.selected) {
            voice.period = period;
            voice.vibratoPhase = 0;
            voice.playing = voice.selected;
            voice.position = effect == 9 ? parameter * 256 * SampleUnit : 0;
            if ((voice.position >> FractionBits) >= voice.playing->length)
                voice.playing = 0;
        }

        updateStep(voice, voice.period);

        switch (effect) {
        case 0xB:
            jumpOrder = parameter;
            breakRow = -1;
            break;
        case 0xC:
            voice.volume = Byte(limit(parameter, 64));
            break;
        case 0xD:
            breakRow = limit((parameter >> 4) * 10 + (parameter & 15), 63);
            break;
        case 0xF:
            if (parameter >= 32)
                pendingTempo_ = parameter;
            else if (parameter)
                speed_ = parameter;
            break;
        }
    }

    if (jumpOrder >= 0 || breakRow >= 0) {
        nextOrder_ = jumpOrder >= 0 ? unsigned(jumpOrder) : order_ + 1;
        nextRow_ = breakRow >= 0 ? unsigned(breakRow) : 0;
    }
}

SignedWord ModPlayer::mixVoice(Voice& voice) const {
    if (!voice.playing)
        return 0;
    const Instrument& instrument = *voice.playing;
    const unsigned value = file_[instrument.offset + (voice.position >> FractionBits)];
    const int signedSample = value < 128 ? int(value) : int(value) - 256;
    voice.position += voice.step;
    if (instrument.loopLength) {
        const Word loopEnd = (instrument.loopStart + instrument.loopLength) * SampleUnit;
        if (voice.position >= loopEnd)
            voice.position = instrument.loopStart * SampleUnit +
                wrapPosition(voice.position - loopEnd, instrument.loopLength * SampleUnit);
    } else if ((voice.position >> FractionBits) >= instrument.length) {
        voice.playing = 0;
    }
    return signedSample * voice.volume;
}

void ModPlayer::advanceTick() {
    if (--tickSamplesLeft_ != 0)
        return;
    if (pendingTempo_) {
        tempo_ = pendingTempo_;
        pendingTempo_ = 0;
    }
    tickSamplesLeft_ = divideWide(5 * sampleRate_, 2 * tempo_);
    if (++tick_ < speed_) {
        applyTickEffects();
        return;
    }
    tick_ = 0;
    order_ = nextOrder_;
    row_ = nextRow_;
    startRow();
}

bool ModPlayer::next(Sample& sample) {
    if (!active_)
        return false;
    SignedWord mixed = 0;
    for (unsigned i = 0; i < 4; ++i)
        {
        Voice& voice = voices_[i];
        if (channelLevels_)
            channelLevels_[i] = voice.playing ? (voice.volume * 15 + 32) / 64 : 0;
        mixed += mixVoice(voice);
        }
    sample = static_cast<Sample>(mixed);
    advanceTick();
    return true;
}
