#include "ay_player.h"

namespace {
typedef char FadeProductFits[KCombinedPsgAmplitude <= 2147483647 / 65535 ? 1 : -1];
typedef char BeeperDcFits[KBeeperSwing <= (2147483647 - 32768) / 65536 ? 1 : -1];
const Word kMaxFrames = 20 * 60 * 50;                 // cap for songs of unknown length, as MOD/SQT
const Word kFadeSeconds = 2;                          // Q3b: fixed fade after the declared length
const Byte kRegisterMask[14] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF, 0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F};
}

AyPlayer::AyPlayer() : tap_(0), tapContext_(0), channels_(0), sliceQ16_(0), spectrumStep_(0), cpcStep_(0),
                       gain_(0), gainStep_(0), rate_(0), sample_(0), endFrames_(0), length_(0), fadeLeft_(0),
                       beeperHigh_(0), beeperDc_(0), open_(false), failed_(false), cpcApplied_(false), fading_(false) {
    fillArray(image_, Byte(0));
}

bool AyPlayer::open(const Byte* data, unsigned size, unsigned rate, volatile int* channels, Word song, const PsgPreferences& preferences) {
    open_ = false;
    failed_ = true;
    if (!data || !rate || rate > 192000 || size > kAyMaxFileSize)
        return false;
    if (file_.open(data, static_cast<Word>(size)) != kAyOk)
        return false;
    if (song == kAyDefaultSong)
        song = file_.firstSong();
    AySong info;
    Word warnings = 0;
    if (file_.song(song, info) != kAyOk || machine_.load(file_, song, &warnings) != kAyOk)
        return false;
    rate_ = rate;
    channels_ = channels;
    spectrumStep_ = divideWide(Wide(AyMachine::kSpectrumCpuHz) << 16, rate);
    cpcStep_ = divideWide(Wide(AyMachine::kCpcCpuHz) << 16, rate);
    sliceQ16_ = 0;
    beeperHigh_ = 0;
    beeperDc_ = 0;
    const Word clocks = static_cast<Word>(spectrumStep_ >> 16);
    beeperScale_[0] = divideWide(Wide(KBeeperSwing) << 16, clocks);
    beeperScale_[1] = divideWide(Wide(KBeeperSwing) << 16, clocks + 1);
    sample_ = 0;
    length_ = info.length;
    endFrames_ = info.length ? info.length : kMaxFrames;
    fading_ = false;
    fadeLeft_ = kFadeSeconds * rate;
    gain_ = 0xFFFF0000u;
    gainStep_ = divideWide(gain_, fadeLeft_);
    fillArray(image_, Byte(0));
    image_[7] = 0xFF;                                  // all channels off until the song writes R7
    cpcApplied_ = false;
    preferences_ = preferences;
    ay_.configure(preferences_, PsgSource(AyMachine::kSpectrumAyHz, KPsgChipUnknown, KPsgChipAy, KPsgMachine), rate);
    ay_.writeRegisters(image_, false);
    open_ = true;
    failed_ = false;
    return true;
}

// Moves the writes of the finished slice into the register image and hands it to the synthesiser once.
void AyPlayer::applyWrites() {
    bool any = false, restart = false;
    AyWrite w;
    while (machine_.popWrite(w)) {
        if (w.reg >= 14)
            continue;                                  // R14/R15 are I/O ports
        image_[w.reg] = w.value & kRegisterMask[w.reg];
        any = true;
        if (w.reg == 13) {
            ay_.writeEnvelopeShape(w.value);
            restart = true;
        }
    }
    if (machine_.cpcMode() && !cpcApplied_) {
        cpcApplied_ = true;                            // CPC AY runs at 1 MHz: re-clock the chip, keep the image
        ay_.configure(preferences_, PsgSource(AyMachine::kCpcAyHz, KPsgChipUnknown, KPsgChipAy, KPsgMachine), rate_);
        if (restart) ay_.writeEnvelopeShape(image_[13]);
        any = true;
    }
    if (any) {
        // The writes were already delivered in order at this synthesis boundary.
        // If a CPC mode transition rebuilt the renderer, restore its register image.
        ay_.writeRegisters(image_);
        if (tap_)
            tap_(tapContext_, sample_, image_, restart);
    }
}

SignedWord AyPlayer::renderBeeper(Word target, Word width) {
    const Word high = machine_.beeperHighClocks(target);
    const Word duty = high - beeperHigh_;
    beeperHigh_ = high;
    const Word clocks = static_cast<Word>(spectrumStep_ >> 16);
    const Word level = duty == width ? Word(KBeeperSwing) :
        (duty * beeperScale_[width != clocks]) >> 16;
    // A constant pin level should settle to silence. Keep fractional state so quiet tails decay.
    beeperDc_ += (static_cast<SignedWord>(level << 16) - beeperDc_) / 512;
    return static_cast<SignedWord>(level) - ((beeperDc_ + 32768) >> 16);
}

bool AyPlayer::next(AudioSample& sample) {
    if (!open_)
        return false;
    if (!fading_ && machine_.frames() >= endFrames_)
        fading_ = true;
    if (fading_ && fadeLeft_ == 0)
        return false;
    // Slice end in T-states, Q16.16 carry: the long-term rate is exact, instruction overshoot is absorbed.
    const Word previousTarget = static_cast<Word>(sliceQ16_ >> 16);
    sliceQ16_ += machine_.cpcMode() ? cpcStep_ : spectrumStep_;
    const Word target = static_cast<Word>(sliceQ16_ >> 16);
    while (!machine_.runUntil(target))
        applyWrites();                                 // write ring nearly full: drain and continue
    applyWrites();
    SignedWord mixed = ay_.renderSample();
    const SignedWord beeper = machine_.beeperActive() ? renderBeeper(target, target - previousTarget) : 0;
    mixed += beeperGain_.apply(beeper, rate_ >= 16000 ? 1 : 2);
    sample = mixed;
    if (fading_) {
        sample = static_cast<AudioSample>((static_cast<SignedWord>(sample) * static_cast<int>(gain_ >> 16)) >> 16);
        gain_ -= gainStep_;
        --fadeLeft_;
    }
    if (channels_)
        for (unsigned i = 0; i < 3; ++i)
            channels_[i] = ay_.channelLevel(i);
    ++sample_;
    return true;
}
