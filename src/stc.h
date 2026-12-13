#ifndef NETBOOK_STC_H
#define NETBOOK_STC_H
#include "vtx_engine.h"

class StcPlayer {
public:
    bool open(const Byte* data, unsigned size, unsigned rate, volatile int* channels, const PsgPreferences& preferences = PsgPreferences());
    bool next(AudioSample& sample);
    Ay38912& psg() { return ay_; }
    bool failed() const { return failed_; }
private:
    struct Voice {
        unsigned cursor, skip, interval, sample, ornament, note, step, left;
        bool envelope;
    };
    bool loadPattern();
    bool readRow();
    bool tick();
    const Byte* data_;
    const Byte* samples_[16];
    const Byte* ornaments_[16];
    const Byte* patterns_[33];
    Ay38912 ay_;
    Voice voices_[3];
    volatile int* channels_;
    unsigned size_, rate_, phase_, positions_, count_, order_, row_, hold_;
    Byte shape_, envelopePeriod_;
    int transpose_;
    bool shapeWritten_, failed_;
};
#endif
