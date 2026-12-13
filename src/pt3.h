#ifndef NETBOOK_PT3_H
#define NETBOOK_PT3_H
#include "vtx_engine.h"

namespace pt3_tables {
extern const unsigned short NotePt33[96];
extern const unsigned short NotePt34[96];
extern const unsigned short NoteSt[96];
extern const unsigned short NoteAsm33[96];
extern const unsigned short NoteAsm34[96];
extern const unsigned short NoteReal33[96];
extern const unsigned short NoteReal34[96];
extern const Byte VolumeOld[256];
extern const Byte VolumeNew[256];
} // namespace pt3_tables

// ProTracker 3 / Vortex Tracker II module (single AY chip). TurboSound
// (second module appended to the file) is not supported; the extra data is ignored.
class Pt3Module {
public:
    static const unsigned MaximumBytes = 65536;
    static bool looksLikePt3(const Byte* data, unsigned size);
    bool parse(const Byte* bytes, unsigned size);

    Byte at(unsigned offset) const { return offset < size_ ? bytes_[offset] : 0; }
    unsigned short word(unsigned offset) const { return static_cast<unsigned short>(at(offset) | (at(offset + 1) << 8)); }
    unsigned size() const { return size_; }
    unsigned version() const { return version_; }
    unsigned toneTable() const { return at(0x63); }
    unsigned initialDelay() const { return at(0x64); }
    unsigned positionCount() const { return at(0x65); }
    unsigned loopPosition() const { return at(0x66); }
    unsigned patternsPointer() const { return word(0x67); }
    unsigned samplePointer(unsigned n) const { return word(0x69 + (n & 31) * 2); }
    unsigned ornamentPointer(unsigned n) const { return word(0xa9 + (n & 15) * 2); }
    unsigned positionPattern(unsigned position) const { return at(0xc9 + position); }
    unsigned short notePeriod(unsigned note) const;

private:
    const Byte* bytes_;
    unsigned size_;
    unsigned version_;
};

// Register-level PT3 engine: one call to tick() per 50 Hz player interrupt.
class Pt3Engine {
public:
    explicit Pt3Engine(const Pt3Module& module);
    // Returns the 14 AY registers; shapeWritten is true when register 13 must (re)start the envelope.
    void tick(Byte* registers, bool& shapeWritten);
    unsigned loopCount() const { return loops_; }
    bool failed() const { return failed_; }

private:
    struct Channel {
        unsigned address;
        unsigned samplePtr, ornamentPtr;
        unsigned sampleLoop, sampleLength, samplePos;
        unsigned ornamentLoop, ornamentLength, ornamentPos;
        unsigned note, volume;
        Byte skipCounter, notesToSkip;
        bool enabled, envelopeEnabled, simpleGliss;
        int tonAccumulator, tonSliding, tonSlideCount, tonSlideDelay, tonSlideStep;
        int tonDelta;
        unsigned slideToNote;
        int amplitudeSliding;
        Byte envelopeSliding, noiseSliding;
        unsigned onOffDelay, offOnDelay, currentOnOff;
        int tone, amplitude;
    };
    void resetNote(Channel&);
    void startEnvelope(Channel&, unsigned);
    void selectSample(Channel&, unsigned);
    void selectOrnament(Channel&, unsigned);
    void interpret(Channel&);
    void changeRegisters(Channel&, Byte& addToEnv, Byte& mixer);
    void loadPosition();

    const Pt3Module& module_;
    Channel ch_[3];
    unsigned delay_, delayCounter_, position_;
    unsigned noiseBase_, addToNoise_;
    unsigned short envBase_;
    int envSlide_, envSlideAdd_, envDelay_, curEnvDelay_;
    int pendingShape_;
    unsigned loops_;
    bool failed_;
};

class Pt3Player {
public:
    Pt3Player(const Pt3Module& module, unsigned sampleRate,
              volatile int* channelLevels = 0, const PsgPreferences& preferences = PsgPreferences());
    bool next(AudioSample& sample);
    Ay38912& psg() { return ay_; }
    bool failed() const { return engine_.failed(); }

private:
    Pt3Engine engine_;
    Ay38912 ay_;
    unsigned sampleRate_, accumulator_;
    bool primed_, playing_;
    Byte lastShape_;
    volatile int* channelLevels_;
};
#endif
