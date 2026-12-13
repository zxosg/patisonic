#include "audio_output.h"

namespace {
const unsigned Silence = 0x55; // ER5 RDevSound's A-law silence byte.

// Q15 Blackman-windowed halfband low-pass. Symmetric pairs and zero taps
// keep arithmetic low. DC gain is exactly one.
const short PairCoefficients[] = {13, -73, 233, -587, 1314, -2953, 10244};
const int CenterCoefficient = 16386;
// Sum of the absolute tap coefficients, including both sides of each pair.
const int TapMagnitude = 16386 + 2 * (13 + 73 + 233 + 587 + 1314 + 2953 + 10244);
typedef char FilterAccumulatorFits[KAudioSourcePeak <= 2147483647 / TapMagnitude ? 1 : -1];
typedef char MasterProductFits[KAudioSourcePeak * TapMagnitude / 32768 <= 2147483647 / 256 ? 1 : -1];
}

AudioOutput::AudioOutput(void* source, NextSample next, bool filtered, unsigned gain)
    : source_(source), read_(next), filtered_(filtered), ended_(false),
      gain_(gain), head_(0), tail_(0) {
    fillArray(history_, AudioSample(0));
}

bool AudioOutput::push() {
    AudioSample sample = 0;
    if (!ended_ && !read_(source_, sample)) {
        ended_ = true;
        tail_ = 15; // Drain the filter delay at the end of a track.
        sample = 0;
    }
    if (ended_) {
        if (tail_ == 0)
            return false;
        --tail_;
    }
    history_[head_] = sample;
    head_ = (head_ + 1) & 31;
    return true;
}

bool AudioOutput::filteredSample(SignedWord& pcm) {
    if (!push())
        return false;
    if (!push()) {
        history_[head_] = 0;
        head_ = (head_ + 1) & 31;
    }
    const unsigned newest = head_ - 1;
    SignedWord sum = CenterCoefficient * history_[(newest - 15) & 31];
    for (unsigned i = 0; i < sizeof PairCoefficients / sizeof PairCoefficients[0]; ++i) {
        const unsigned lag = 2 + i * 2;
        const int pair = history_[(newest - lag) & 31] +
                         history_[(newest - (30 - lag)) & 31];
        sum += PairCoefficients[i] * pair;
    }
    pcm = sum / 32768;
    return true;
}

bool AudioOutput::next(Byte& alaw, unsigned targetGain) {
    SignedWord pcm = 0;
    if (filtered_) {
        if (!filteredSample(pcm))
            return false;
    } else {
        AudioSample sample;
        if (!read_(source_, sample))
            return false;
        pcm = sample;
    }

    // Shape peaks before master attenuation so the volume ratio stays linear.
    if (pcm > 24576)
        pcm = 24576 + ((pcm - 24576) >> 3);
    else if (pcm < -24576)
        pcm = -24576 - ((-pcm - 24576) >> 3);
    gain_.setTarget(targetGain);
    pcm = gain_.apply(pcm, 2);
    if (pcm > 32767)
        pcm = 32767;
    else if (pcm < -32768)
        pcm = -32768;
    alaw = gain_.current() == 0 ? Byte(Silence) : encodeAlaw(Pcm16(pcm));
    return true;
}
