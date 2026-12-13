#ifndef NETBOOK_MIXER_PROFILES_H
#define NETBOOK_MIXER_PROFILES_H

enum MixerProfile {
    KMixerBalancedProfile, KMixerSpectrumProfile, KMixerFuseProfile,
    KMixerAyProfile, KMixerBeeperProfile, KMixerCustomProfile
};

struct MixerLevels {
    int ay;
    int beeper;
};

inline MixerLevels mixerPreset(MixerProfile profile) {
    static const MixerLevels presets[] = {{100, 33}, {100, 100}, {100, 69}, {100, 0}, {0, 100}};
    // The Custom command edits the current levels instead of choosing a preset.
    return presets[profile < KMixerCustomProfile ? profile : KMixerBalancedProfile];
}

inline MixerProfile mixerProfile(MixerLevels levels) {
    for (int i = KMixerBalancedProfile; i < KMixerCustomProfile; ++i) {
        const MixerProfile profile = static_cast<MixerProfile>(i);
        const MixerLevels preset = mixerPreset(profile);
        if (levels.ay == preset.ay && levels.beeper == preset.beeper)
            return profile;
    }
    return KMixerCustomProfile;
}

inline MixerLevels restoreMixerLevels(MixerLevels saved) {
    const MixerLevels defaults = mixerPreset(KMixerBalancedProfile);
    if (saved.ay < 0 || saved.ay > 100) saved.ay = defaults.ay;
    if (saved.beeper < 0 || saved.beeper > 100) saved.beeper = defaults.beeper;
    return saved;
}

#endif
