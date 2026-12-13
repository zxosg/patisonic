#ifndef NETBOOK_AUDIO_OUTPUT_H
#define NETBOOK_AUDIO_OUTPUT_H

#include "vtx_engine.h"

typedef bool (*NextSample)(void*, AudioSample&);

inline unsigned gainForPercent(unsigned percent) {
    return (percent * 256 + 50) / 100;
}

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
    unsigned gain_, head_, tail_;
    AudioSample history_[32];
};

#endif
