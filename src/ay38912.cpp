#include "vtx_engine.h"

// AY renderer adapted from QL32-mod/src/music/ay38912.cpp.
namespace {
Word nonzero(Word value) { return value ? value : 1; }
// The chip is evaluated at kOversample times the output rate and box-filtered, which
// removes most of the aliasing of high tone/noise rates at the 22.05 kHz output rate.
const Word kOversample = 4;
// Relative AY-3-8910 DAC levels (about 3 dB per step) from the commonly published
// measurements, scaled to the nominal PSG voice amplitude. The previous table was far too loud at mid levels and
// saturated levels 13..15. Behaviour cross-checked against zxtune's AYM device
// (vitamin-caig/zxtune, LGPL-3.0; used as a behavioural reference only, no code copied).
const Pcm16 Amplitude[16] = {
    0, 41, 59, 86, 126, 186, 264, 440,
    519, 840, 1197, 1527, 2042, 2602, 3300, KPsgVoiceAmplitude
};
// YM2149 data derived from Peter Sovietov’s Ayumi (MIT), see docs/PSG_MODELS.md.
const Pcm16 YmEnvelopeDac[32] = {
    0, 0, 19, 32, 45, 57, 70, 82,
    100, 122, 144, 165, 199, 239, 279, 319,
    379, 455, 531, 608, 724, 867, 1009, 1151,
    1367, 1640, 1914, 2189, 2602, 3105, 3604, 4096
};
const Pcm16 YmFixedDac[16] = {
    0, 32, 57, 82, 122, 165, 239, 319,
    455, 608, 867, 1151, 1640, 2189, 3105, 4096
};
Word phaseStep(Word clock, Word sampleRate,
                        Word divider, Word period) {
    if (period == 0) period = 1;
    const Wide denominator = static_cast<Wide>(sampleRate) *
                                     divider * period;
    if (denominator == 0) return 0;
    return divideWide(static_cast<Wide>(clock) << 32, denominator);
}
} // namespace

void Ay38912::reset(Word clockHz, Word sampleRate, PsgChip chip) {
    config_ = resolvePsg(PsgPreferences(), PsgSource(clockHz ? clockHz : 1773400, chip));
    fixedDac_ = chip == KPsgChipYm2149 ? YmFixedDac : Amplitude;
    envelopeDac_ = chip == KPsgChipYm2149 ? YmEnvelopeDac : Amplitude;
    gainStep_ = sampleRate >= 16000 ? 1 : 2;
    clockHz_ = clockHz ? clockHz : 1773400;
    sampleRate_ = (sampleRate ? sampleRate : 22050) * kOversample;
    fillArray(registers_, Byte(0));
    fillArray(levelOverride_, SignedByte(-1));
    fillArray(direct_, false);
    fillArray(activity_, 0UL);
    fillArray(tonePhase_, Word(0));
    fillArray(toneStep_, Word(0));
    fillArray(ultrasonic_, false);
    noisePhase_ = 0;
    clocksPerTick_ = divideWide(clockHz_, sampleRate_);
    fractionalClocksPerTick_ = clockHz_ - clocksPerTick_ * sampleRate_;
    envelopePeriodClocks_ = 0;
    envelopeClocks_ = envelopeFraction_ = pendingEnvelopeSteps_ = 0;
    noiseLfsr_ = 0x1ffff;
    envelopeMask_ = chip == KPsgChipYm2149 ? 31 : 15;
    envelopeStep_ = 0;
    envelopeShape_ = 0;
    envelopeLevel_ = envelopeMask_;
    envelopeHolding_ = false;
    dcLevel_ = 0;
    updateSteps();
}

void Ay38912::configure(const PsgPreferences& preferences, const PsgSource& source, Word rate) {
    const PsgConfiguration resolved = resolvePsg(preferences, source);
    reset(resolved.clockHz, rate, resolved.effective);
    config_ = resolved;
}

void Ay38912::updateSteps() {
    for (unsigned channel = 0; channel < 3; ++channel) {
        const Word period = nonzero(
            registers_[channel * 2] |
            ((registers_[channel * 2 + 1] & 0x0f) << 8));
        toneStep_[channel] = phaseStep(clockHz_, sampleRate_, 16, period);
        ultrasonic_[channel] = static_cast<Wide>(clockHz_) >=
                               static_cast<Wide>(sampleRate_) * 4 * period;
    }
    const Word noisePeriod = nonzero(registers_[6] & 0x1f);
    // Noise events fire on phase bit 31, so the divider is doubled.
    noiseStep_ = phaseStep(clockHz_, sampleRate_, 32, noisePeriod);
    const Word envelopePeriod =
        nonzero(registers_[11] | (registers_[12] << 8));
    updateEnvelopePeriod(envelopePeriod);
}

void Ay38912::updateEnvelopePeriod(Word period) {
    const Word interval = period << (envelopeMask_ == 31 ? 3 : 4);
    if (interval == envelopePeriodClocks_)
        return;
    envelopePeriodClocks_ = interval;
    envelopeWholeSteps_ = clocksPerTick_ < interval ? 0 : divideWide(clocksPerTick_, interval);
    envelopeClocksPerTick_ = clocksPerTick_ - envelopeWholeSteps_ * interval;
    // Carry the elapsed part of the old interval through rapid period writes.
    if (envelopeClocks_ >= interval) {
        const Word steps = divideWide(envelopeClocks_, interval);
        pendingEnvelopeSteps_ += steps;
        envelopeClocks_ -= steps * interval;
    }
}

void Ay38912::advanceEnvelope(Word steps) {
    const Word position = envelopeStep_ + steps;
    if (position <= envelopeMask_) {
        envelopeStep_ = static_cast<Byte>(position);
    } else if ((envelopeShape_ & 0x08) == 0) {
        envelopeLevel_ = 0;
        envelopeHolding_ = true;
        return;
    } else if ((envelopeShape_ & 0x01) != 0) {
        const bool high = ((envelopeShape_ & 0x04) != 0) != ((envelopeShape_ & 0x02) != 0);
        envelopeLevel_ = high ? envelopeMask_ : 0;
        envelopeHolding_ = true;
        return;
    } else {
        // Wrapping a repeating ramp retains only its position and segment parity.
        if ((envelopeShape_ & 0x02) && (position & (envelopeMask_ + 1)))
            envelopeShape_ ^= 0x04;
        envelopeStep_ = static_cast<Byte>(position & envelopeMask_);
    }
    envelopeLevel_ = (envelopeShape_ & 0x04) ? envelopeStep_ : envelopeMask_ - envelopeStep_;
}

void Ay38912::restartEnvelope(Byte shape) {
    envelopeShape_ = shape & 0x0f;
    envelopeStep_ = 0;
    const bool attack = (envelopeShape_ & 0x04) != 0;
    envelopeLevel_ = attack ? 0 : envelopeMask_;
    envelopeHolding_ = false;
    envelopeClocks_ = envelopeFraction_ = pendingEnvelopeSteps_ = 0;
}

void Ay38912::writeRegisters(const Byte* registers,
                             bool forceEnvelopeRestart) {
    if (forceEnvelopeRestart || (registers[13] & 0x0f) != (registers_[13] & 0x0f))
        restartEnvelope(registers[13]);
    for (unsigned i = 0; i < sizeof registers_; ++i)
        registers_[i] = registers[i];
    updateSteps();
}

unsigned Ay38912::channelLevel(unsigned voice) const {
    if (voice >= 3)
        return 0;
    if (direct_[voice])
        return directValue_[voice] ? 15 : 0;
    return activity_[voice] >> 16;
}

AudioSample Ay38912::renderSample() {
    SignedWord sum = 0;
    for (Word i = 0; i < kOversample; ++i) sum += renderTick();
    const SignedWord level = sum / static_cast<SignedWord>(kOversample);
    // The chip output is unipolar (a gated level, not a +-level square). The line DAC is AC
    // coupled, so remove the running mean (~7 Hz corner). This keeps the envelope's own
    // sawtooth/triangle component audible, which a bipolar square-times-level mix loses.
    const SignedWord out = level - dcLevel_;
    dcLevel_ += out / 512;
    return gain_.apply(out, gainStep_);
}

SignedWord Ay38912::renderTick() {
    noisePhase_ += noiseStep_;
    if ((noisePhase_ & 0x80000000u) != 0) {
        noisePhase_ &= 0x7fffffffu;
        const Word feedback = (noiseLfsr_ ^ (noiseLfsr_ >> 3)) & 1u;
        noiseLfsr_ = (noiseLfsr_ >> 1) | (feedback << 16);
    }

    if (!envelopeHolding_) {
        Word steps = envelopeWholeSteps_ + pendingEnvelopeSteps_;
        pendingEnvelopeSteps_ = 0;
        envelopeFraction_ += fractionalClocksPerTick_;
        envelopeClocks_ += envelopeClocksPerTick_;
        if (envelopeFraction_ >= sampleRate_) {
            envelopeFraction_ -= sampleRate_;
            ++envelopeClocks_;
        }
        if (envelopeClocks_ >= envelopePeriodClocks_) {
            envelopeClocks_ -= envelopePeriodClocks_;
            ++steps;
        }
        if (steps)
            advanceEnvelope(steps);
    }

    SignedWord mixed = 0;
    const Byte mixer = registers_[7];
    for (unsigned channel = 0; channel < 3; ++channel) {
        tonePhase_[channel] += toneStep_[channel];
        if (direct_[channel]) {
            mixed += directValue_[channel];
            continue;
        }
        // Tones above a quarter of the oversampled rate cannot be represented and would alias
        // into a fixed audible whistle (songs use period 0..2 as a "DC" trick). A real chip
        // toggles there at an inaudible rate, so output the mean of the square, half level.
        const bool ultrasonic = ultrasonic_[channel];
        const bool tone = (mixer & (1u << channel)) != 0 || ultrasonic ||
                          (tonePhase_[channel] & 0x80000000u) == 0;
        const bool noise = (mixer & (1u << (channel + 3))) != 0 ||
                           (noiseLfsr_ & 1u) != 0;
        const Byte volume = registers_[8 + channel];
        const Byte level = levelOverride_[channel] >= 0
            ? static_cast<Byte>(levelOverride_[channel] & 0x0f)
            : ((volume & 0x10) != 0 ? envelopeLevel_ : volume & 0x0f);
        const bool envelope = levelOverride_[channel] < 0 && (volume & 0x10) != 0;
        const SignedWord amplitude = (envelope ? envelopeDac_ : fixedDac_)[level];
        if (amplitude != 0)
            mixed += tone && noise
                ? ((mixer & (1u << channel)) == 0 && ultrasonic ? amplitude / 2 : amplitude)
                : 0;
        // Track the audible, mixer-gated channel signal with a ~60 ms follower.
        // This replaces the old static register-volume display and averages tone/noise
        // transitions so the UI can sample it reliably at 10 Hz.
        const Byte meterLevel = envelope && envelopeMask_ == 31 ? level >> 1 : level;
        const unsigned target = tone && noise ? (meterLevel < 8 ? meterLevel * 2 : 15) : 0;
        const unsigned long targetQ16 = target << 16;
        const long difference = long(targetQ16) - long(activity_[channel]);
        activity_[channel] = static_cast<unsigned long>(long(activity_[channel]) + difference / 4096);
    }
    return mixed;
}

