#include "ay_player.h"

namespace {
const Word kMaxFrames = 20 * 60 * 50;                 // cap for songs of unknown length, as MOD/SQT
const Byte kRegisterMask[14] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF, 0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F};
}

AyPlayer::AyPlayer() : tap_(0), tapContext_(0), channels_(0), sliceQ16_(0), spectrumStep_(0), cpcStep_(0),
                       rate_(0), sample_(0), endFrames_(0), open_(false), failed_(false), cpcApplied_(false) {
    fillArray(image_, Byte(0));
}

bool AyPlayer::open(const Byte* data, unsigned size, unsigned rate, volatile int* channels, Word song) {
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
    sample_ = 0;
    endFrames_ = info.length ? info.length : kMaxFrames;
    fillArray(image_, Byte(0));
    image_[7] = 0xFF;                                  // all channels off until the song writes R7
    cpcApplied_ = false;
    ay_.reset(AyMachine::kSpectrumAyHz, rate);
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
        if (w.reg == 13)
            restart = true;
    }
    if (machine_.cpcMode() && !cpcApplied_) {
        cpcApplied_ = true;                            // CPC AY runs at 1 MHz: re-clock the chip, keep the image
        ay_.reset(AyMachine::kCpcAyHz, rate_);
        any = true;
    }
    if (any) {
        ay_.writeRegisters(image_, restart);
        if (tap_)
            tap_(tapContext_, sample_, image_, restart);
    }
}

bool AyPlayer::next(Sample& sample) {
    if (!open_ || machine_.frames() >= endFrames_)
        return false;
    // Slice end in T-states, Q16.16 carry: the long-term rate is exact, instruction overshoot is absorbed.
    sliceQ16_ += machine_.cpcMode() ? cpcStep_ : spectrumStep_;
    const Word target = static_cast<Word>(sliceQ16_ >> 16);
    while (!machine_.runUntil(target))
        applyWrites();                                 // write ring nearly full: drain and continue
    applyWrites();
    sample = ay_.renderSample();
    if (channels_)
        for (unsigned i = 0; i < 3; ++i)
            channels_[i] = ay_.channelLevel(i);
    ++sample_;
    return true;
}
