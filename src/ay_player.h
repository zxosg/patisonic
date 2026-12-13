#ifndef NETBOOK_AY_PLAYER_H
#define NETBOOK_AY_PLAYER_H
// ZXAYEMUL player: runs AyMachine (shared Z80 core) in slices of one output sample and feeds the resulting AY
// register writes to the existing Ay38912 synthesiser, unchanged. Same shape as StcPlayer: open() then next().
// The object is large (~66 KB, the 64 KB Z80 image): allocate it once on the heap, never on a thread stack.
#include "ay_machine.h"

const Word kAyDefaultSong = 0xFFFF;   // open(): use the file's first song

class AyPlayer {
public:
    AyPlayer();
    // data must stay valid while playing. rate is the output sample rate in Hz (non-zero).
    bool open(const Byte* data, unsigned size, unsigned rate, volatile int* channels, Word song = kAyDefaultSong);
    // Renders one output sample; false when the song ends. After the declared length (or the 20-minute cap when the
    // length is 0) the output fades linearly to silence over a fixed 2 s while the machine keeps running.
    bool next(AudioSample& sample);
    // Linear gains in Q8, where 256 is unity. Updated between playback chunks.
    void setMix(unsigned ayGain, unsigned beeperGain) { ayGain_ = ayGain; beeperGain_ = beeperGain; }
    bool failed() const { return failed_; }
    Word frames() const { return machine_.frames(); }
    Word lengthFrames() const { return length_; }   // declared length at 50 Hz, 0 = unknown
    const AyMachine& machine() const { return machine_; }
    // Test hook: called with every register image handed to Ay38912 (nullptr in production).
    typedef void (*Tap)(void* context, Word sampleIndex, const Byte* registers, bool restart13);
    void setTap(Tap tap, void* context) { tap_ = tap; tapContext_ = context; }

private:
    void applyWrites();
    SignedWord renderBeeper(Word target, Word width);

    AyFile file_;
    AyMachine machine_;
    Ay38912 ay_;
    Byte image_[14];
    Tap tap_;
    void* tapContext_;
    volatile int* channels_;
    Wide sliceQ16_, spectrumStep_, cpcStep_;   // T-states per output sample, Q16.16
    Word gain_, gainStep_;                     // fade gain, Q16.16 (65535.0 = unity)
    Word rate_, sample_, endFrames_, length_, fadeLeft_;
    Word ayGain_, beeperGain_, beeperHigh_, beeperScale_[2];
    SignedWord beeperDc_;
    bool open_, failed_, cpcApplied_, fading_;
};

#endif
