#ifndef NETBOOK_PSG_CONFIG_H
#define NETBOOK_PSG_CONFIG_H

enum PsgChip { KPsgChipUnknown, KPsgChipAy, KPsgChipYm2149 };
enum PsgReason { KPsgOverride, KPsgMetadata, KPsgMachine, KPsgConvention, KPsgFallback };
enum PsgClockPreset { KPsgClockAuto, KPsgClockCpc, KPsgClockPentagon, KPsgClockSpectrum,
                      KPsgClockMsx, KPsgClockAtari, KPsgClockCount };

struct PsgPreferences {
    PsgChip requested, fallback;
    PsgClockPreset clock;
    PsgPreferences() : requested(KPsgChipUnknown), fallback(KPsgChipAy), clock(KPsgClockAuto) {}
};

struct PsgSource {
    unsigned clockHz;
    PsgChip detected, inferred;
    PsgReason inferenceReason;
    explicit PsgSource(unsigned hz, PsgChip metadata = KPsgChipUnknown,
                       PsgChip inference = KPsgChipUnknown, PsgReason reason = KPsgConvention)
        : clockHz(hz), detected(metadata), inferred(inference), inferenceReason(reason) {}
};

struct PsgConfiguration {
    PsgChip requested, detected, inferred, effective;
    PsgReason reason;
    unsigned clockHz;
    bool clockOverridden;
};

inline PsgConfiguration resolvePsg(const PsgPreferences& preferences, const PsgSource& source) {
    static const unsigned clocks[] = {0, 1000000, 1750000, 1773400, 1789773, 2000000};
    const bool overrideClock = preferences.clock > KPsgClockAuto && preferences.clock < KPsgClockCount;
    PsgConfiguration result = {preferences.requested, source.detected, source.inferred,
                              preferences.fallback == KPsgChipYm2149 ? KPsgChipYm2149 : KPsgChipAy,
                              KPsgFallback, overrideClock ? clocks[preferences.clock] : source.clockHz,
                              overrideClock};
    if (preferences.requested == KPsgChipAy || preferences.requested == KPsgChipYm2149) {
        result.effective = preferences.requested;
        result.reason = KPsgOverride;
    } else if (source.detected != KPsgChipUnknown) {
        result.effective = source.detected;
        result.reason = KPsgMetadata;
    } else if (source.inferred != KPsgChipUnknown) {
        result.effective = source.inferred;
        result.reason = source.inferenceReason;
    }
    return result;
}

#endif
