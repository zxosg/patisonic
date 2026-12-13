#ifndef NETBOOK_SOUND_DEVICES_H
#define NETBOOK_SOUND_DEVICES_H

// Nominal amplitudes in signed PCM units. The DAC curve and clock are separate.
enum {
    KPsgVoiceAmplitude = 4096,
    KPsgAmplitude = 3 * KPsgVoiceAmplitude,
    KBeeperSwing = 12288,
    KCombinedPsgAmplitude = KPsgAmplitude + KBeeperSwing,
    KAudioSourcePeak = 32768  // four signed 8-bit MOD voices at volume 64
};

inline unsigned gainForPercent(unsigned percent) {
    return percent >= 100 ? 256 : (percent * 256 + 50) / 100;
}

class GainRamp {
public:
    explicit GainRamp(unsigned gain = 256) : gain_(gain < 256 ? gain : 256), target_(gain_) {}
    void reset(unsigned gain) { gain_ = target_ = gain < 256 ? gain : 256; }
    void setTarget(unsigned gain) { target_ = gain < 256 ? gain : 256; }
    unsigned current() const { return gain_; }
    int apply(int sample, unsigned step) {
        if (gain_ < target_) {
            const unsigned change = target_ - gain_;
            gain_ += change < step ? change : step;
        } else if (gain_ > target_) {
            const unsigned change = gain_ - target_;
            gain_ -= change < step ? change : step;
        }
        return gain_ == 256 ? sample : sample * static_cast<int>(gain_) / 256;
    }

private:
    unsigned gain_, target_;
};

#endif
