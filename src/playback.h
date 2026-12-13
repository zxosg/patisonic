#ifndef NETBOOK_PLAYBACK_H
#define NETBOOK_PLAYBACK_H
#include <e32base.h>
#include <f32file.h>

#include "track_format.h"
#include "mixer_profiles.h"
#include "psg_config.h"
enum TPlaybackAction { EPlayAudio, EPauseAudio, EStopAudio };

struct TPlayback
    {
    TPlayback() : iAction(EPlayAudio), iVolume(100), iAyVolume(mixerPreset(KMixerBalancedProfile).ay),
        iBeeperVolume(mixerPreset(KMixerBalancedProfile).beeper), iPaused(EFalse), iCompleted(EFalse),
        iElapsedSeconds(0), iTotalSeconds(-1), iActivePsg(0), iFiltered(ETrue)
        { for (TInt i = 0; i < 4; ++i) iChannelLevel[i] = 0; }
    unsigned Rate() const { return iFiltered ? 16000 : 8000; }
    TInt Percent() const { return iVolume; }
    void ChangeVolume(TInt aDirection);
    MixerLevels Mix() const { const MixerLevels levels = {iAyVolume, iBeeperVolume}; return levels; }
    void SetMix(MixerLevels levels) { iAyVolume = levels.ay; iBeeperVolume = levels.beeper; }
    TFileName iPath;
    volatile TInt iAction;
    volatile TInt iVolume;
    volatile TInt iAyVolume;
    volatile TInt iBeeperVolume;
    volatile TInt iPaused;
    volatile TInt iCompleted;
    volatile TInt iElapsedSeconds;
    volatile TInt iTotalSeconds;
    volatile TInt iChannelLevel[4];
    PsgPreferences iPsgPreferences;
    volatile TUint iActivePsg;
    TBool iFiltered;
    };

TInt PlaybackThread(TAny* aState);
#endif
