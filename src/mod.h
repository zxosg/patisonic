#ifndef NETBOOK_MOD_H
#define NETBOOK_MOD_H

#include "vtx_engine.h"

// Four-channel M.K. renderer. The caller retains the file during playback.
class ModPlayer {
public:
    static const unsigned MaximumFileBytes = 512 * 1024;
    ModPlayer() : channelLevels_(0) {}
    void setChannelLevels(volatile int* levels) { channelLevels_ = levels; }
    bool open(const Byte* file, unsigned size, unsigned sampleRate);
    bool next(AudioSample& sample);

private:
    struct Instrument {
        unsigned offset, length, loopStart, loopLength;
        Byte volume, fineTune;
    };

    struct Voice {
        const Instrument* selected;
        const Instrument* playing;
        const Instrument* triggered;
        const Instrument* delayedInstrument;
        Word position, step;
        Byte volume;
        unsigned period, target, effect, parameter, portamento, vibrato, vibratoPhase;
        unsigned delayedPeriod, loopRow, loopCount;
        bool delayedVolume;
    };

    void trigger(Voice& voice, const Instrument* instrument, unsigned period, Word position);
    void updateStep(Voice& voice, unsigned period);
    void applyTickEffects();
    void startRow();
    SignedWord mixVoice(Voice& voice) const;
    void advanceTick();

    const Byte* file_;
    Instrument instruments_[31];
    Voice voices_[4];
    unsigned sampleRate_, tickSamplesLeft_;
    unsigned order_, row_, nextOrder_, nextRow_, tick_, speed_, tempo_, pendingTempo_;
    unsigned patternDelay_;
    bool active_;
    volatile int* channelLevels_;
};

#endif
