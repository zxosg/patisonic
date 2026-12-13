#ifndef NETBOOK_PLAYBACK_H
#define NETBOOK_PLAYBACK_H
#include <e32base.h>
#include <f32file.h>

#include "track_format.h"
enum TPlaybackAction { EPlayAudio, EPauseAudio, EStopAudio };

struct TPlayback
    {
    TPlayback() : iAction(EPlayAudio), iVolume(100), iAyVolume(100), iBeeperVolume(100), iPaused(EFalse), iCompleted(EFalse),
        iElapsedSeconds(0), iTotalSeconds(-1), iFiltered(ETrue)
        { for (TInt i = 0; i < 4; ++i) iChannelLevel[i] = 0; }
    unsigned Rate() const { return iFiltered ? 16000 : 8000; }
    TInt Percent() const { return iVolume; }
    void ChangeVolume(TInt aDirection);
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
    TBool iFiltered;
    };

TInt PlaybackThread(TAny* aState);
#endif
