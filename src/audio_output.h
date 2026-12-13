#ifndef NETBOOK_AUDIO_OUTPUT_H
#define NETBOOK_AUDIO_OUTPUT_H

#include "vtx_engine.h"

typedef bool (*NextSample)(void*, AudioSample&);

class AudioOutput {
public:
    AudioOutput(void* source, NextSample next, bool filtered, unsigned gain);
    bool next(Byte& alaw, unsigned targetGain);

private:
    bool filteredSample(SignedWord& pcm);
    bool push();

    void* source_;
    NextSample read_;
    bool filtered_, ended_;
    GainRamp gain_;
    unsigned head_, tail_;
    AudioSample history_[32];
};

#endif
