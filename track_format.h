#ifndef PATISONIC_TRACK_FORMAT_H
#define PATISONIC_TRACK_FORMAT_H
#include <e32base.h>

enum TTrackFormat { EVtx, EYm, EPt3, EMod, ESqt, EStc, EUnsupported };
const TUid KPlayerUid = {0x0F4E4250};

inline TTrackFormat TrackFormat(const TDesC& name)
    {
    if (name.Length() >= 4)
        {
        const TPtrC suffix = name.Right(4);
        if (suffix.CompareF(_L(".vtx")) == 0) return EVtx;
        if (suffix.CompareF(_L(".pt3")) == 0) return EPt3;
        if (suffix.CompareF(_L(".mod")) == 0) return EMod;
        if (suffix.CompareF(_L(".sqt")) == 0) return ESqt;
        if (suffix.CompareF(_L(".stc")) == 0) return EStc;
        }
    if (name.Length() >= 3 && name.Right(3).CompareF(_L(".ym")) == 0)
        return EYm;
    return EUnsupported;
    }

#endif
