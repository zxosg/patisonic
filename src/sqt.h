#ifndef NETBOOK_SQT_H
#define NETBOOK_SQT_H
#include "vtx_engine.h"

class SqtModule {
public:
    bool open(const Byte* data, unsigned size);
    Byte at(unsigned offset) const { return offset < size_ ? data_[offset] : 0; }
    unsigned word(unsigned offset) const;
    unsigned samplesPointer() const { return word(2); }
    unsigned ornamentsPointer() const { return word(4); }
    unsigned patternsPointer() const { return word(6); }
    unsigned positionsPointer() const { return word(8); }
    unsigned loopPointer() const { return word(10); }
private:
    const Byte* data_;
    unsigned size_, base_, tableEnd_;
};

class SqtEngine {
public:
    explicit SqtEngine(const SqtModule& module);
    void tick(Byte* registers, bool& shapeWritten);
    unsigned loopCount() const { return loops_; }

private:
    struct Channel {
        unsigned address, samplePtr, pointInSample, ornamentPtr, pointInOrnament, ix27;
        unsigned short ton;
        Byte volume, amplitude, note, ix21;
        short slideStep, sliding;
        SignedByte sampleTik, ornamentTik, transpose;
        bool enabled, envelope, ornament, gliss;
        bool mixNoise, mixTon, b4, b6, b7;
    };
    void command(Channel&, unsigned& ptr, int a);
    void startSample(Channel&, unsigned);
    void startOrnament(Channel&, unsigned);
    void afterNote(Channel&, unsigned& ptr);
    void repeatLast(Channel&, unsigned& ptr);
    void interpret(Channel&);
    void registersFor(Channel&, Byte& mixer);
    void loadPosition(Channel&, bool first);

    const SqtModule& m_;
    Channel ch_[3];   // A, B, C
    Byte delay_, delayCounter_, lines_, noise_, envFine_;
    unsigned positions_, loops_;
    int pendingShape_;
};

class SqtPlayer {
public:
    SqtPlayer(const SqtModule& module, unsigned rate, volatile int* channels, const PsgPreferences& preferences = PsgPreferences());
    bool next(AudioSample& sample);
    Ay38912& psg() { return ay_; }
private:
    SqtEngine engine_;
    Ay38912 ay_;
    unsigned rate_, phase_;
    Byte lastShape_;
    volatile int* channels_;
};
#endif
