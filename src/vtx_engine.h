#ifndef NETBOOK_VTX_ENGINE_H
#define NETBOOK_VTX_ENGINE_H

#include "sound_devices.h"
#include "psg_config.h"

typedef unsigned char Byte;
typedef signed char SignedByte;
typedef short Pcm16;
typedef int AudioSample;
typedef unsigned int Word;
typedef int SignedWord;
typedef unsigned long long Wide;

// A small unsigned divider keeps the ER5 build independent of libgcc's
// interworking division objects. Only the low 32 bits of the quotient are used.
inline Word divideWide(Wide numerator, Wide denominator) {
    Wide remainder = 0;
    Word quotient = 0;
    for (unsigned bit = 0; bit < 64; ++bit) {
        remainder = (remainder << 1) | (numerator >> 63);
        numerator <<= 1;
        quotient <<= 1;
        if (remainder >= denominator) {
            remainder -= denominator;
            quotient |= 1;
        }
    }
    return quotient;
}

template <class T, unsigned N>
void fillArray(T (&data)[N], T value) {
    for (unsigned i = 0; i < N; ++i)
        data[i] = value;
}

class Ay38912 {
public:
    void reset(Word clockHz, Word sampleRate, PsgChip chip = KPsgChipUnknown);
    void configure(const PsgPreferences& preferences, const PsgSource& source, Word sampleRate);
    PsgChip chip() const { return config_.effective; }
    const PsgConfiguration& configuration() const { return config_; }
    GainRamp& gain() { return gain_; }
    // forceEnvelopeRestart: every register 13 write restarts the envelope (YM semantics).
    void writeRegisters(const Byte* registers,
                        bool forceEnvelopeRestart = false);
    // Per-voice DAC overrides. Direct input is a unipolar DAC level in 0..KPsgVoiceAmplitude.
    void setLevelOverride(unsigned voice, int level) { levelOverride_[voice] = static_cast<SignedByte>(level); }
    void setDirectSample(unsigned voice, bool active, AudioSample value = 0) {
        if (voice >= 3) return;
        direct_[voice] = active;
        directValue_[voice] = value < 0 ? 0 : value > KPsgVoiceAmplitude ? KPsgVoiceAmplitude : value;
    }
    unsigned channelLevel(unsigned voice) const;
    void writeEnvelopeShape(Byte shape) { registers_[13] = shape & 0x0f; restartEnvelope(shape); }
    void restartEnvelopeNow() { restartEnvelope(registers_[13]); }
    // Sync-buzzer: restart the envelope with an explicit shape without changing register 13.
    void restartEnvelopeShape(Byte shape) { restartEnvelope(shape); }
    AudioSample renderSample();

private:
    friend struct PsgTestAccess;
    void restartEnvelope(Byte shape);
    void updateSteps();
    void updateEnvelopePeriod(Word period);
    void advanceEnvelope(Word steps);
    SignedWord renderTick();
    PsgConfiguration config_;
    const Pcm16* fixedDac_;
    const Pcm16* envelopeDac_;
    GainRamp gain_;
    unsigned gainStep_;
    Word clockHz_;
    Word sampleRate_;
    Byte registers_[14];
    unsigned long activity_[3];
    Word tonePhase_[3];
    Word toneStep_[3];
    Word noiseStep_;
    Word noisePhase_;
    Word clocksPerTick_, fractionalClocksPerTick_;
    Word envelopePeriodClocks_, envelopeWholeSteps_, envelopeClocksPerTick_;
    Word envelopeClocks_, envelopeFraction_, pendingEnvelopeSteps_;
    Word noiseLfsr_;
    Byte envelopeMask_;
    Byte envelopeStep_;
    Byte envelopeShape_;
    Byte envelopeLevel_;
    bool envelopeHolding_;
    SignedWord dcLevel_;
    SignedByte levelOverride_[3];
    bool direct_[3];
    bool ultrasonic_[3];
    Pcm16 directValue_[3];
};

struct VtxHeader {
    Word clock;
    PsgChip chip;
    unsigned rate;
    unsigned registerBytes;
    const Byte* compressed;
    unsigned compressedSize;
};

const unsigned MaxVtxFile = 256 * 1024;
const unsigned MaxVtxRegisters = 512 * 1024;

bool parseVtx(const Byte* data, unsigned size, VtxHeader& header);
bool decodeVtx(const VtxHeader& header, Byte* registers);
Byte encodeAlaw(Pcm16 pcm);

bool decodeLh5(const Byte* compressed, unsigned size, Byte* data, unsigned unpacked);

struct RegisterTrack {
    const Byte* data;
    unsigned frames, rate, stride;
    Word clock;
    bool planar;
};

enum LhaMethod { LhaNone, LhaStored, LhaLh5, LhaInvalid };
LhaMethod inspectLha(const Byte*& bytes, unsigned& size, unsigned& unpacked);
bool parseYm(const Byte* data, unsigned size, RegisterTrack& track);

class VtxPlayer {
public:
    VtxPlayer(const VtxHeader& header, const Byte* registers, unsigned sampleRate,
              volatile int* channelLevels = 0, const PsgPreferences& preferences = PsgPreferences());
    VtxPlayer(const RegisterTrack& track, unsigned sampleRate,
              volatile int* channelLevels = 0, const PsgPreferences& preferences = PsgPreferences());
    bool next(AudioSample& sample);
    Ay38912& psg() { return ay_; }

private:
    void loadFrame();
    Ay38912 ay_;
    const Byte* registers_;
    unsigned frames_, frame_, rate_, sampleRate_, accumulator_, stride_;
    bool planar_;
    Byte lastShape_;
    bool playing_;
    volatile int* channelLevels_;
};

#endif
