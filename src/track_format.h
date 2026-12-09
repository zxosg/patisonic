#ifndef PATISONIC_TRACK_FORMAT_H
#define PATISONIC_TRACK_FORMAT_H
#include <e32base.h>
#include <f32file.h>

enum TTrackFormat { EVtx, EYm, EPt3, EMod, ESqt, EStc, EAy, EUnsupported };
const TUid KPlayerUid = {0x0F4E4250};

// A multi-song .ay file is exposed as one entry per song: "path.ay?N" with a 1-based song number. '?' cannot occur
// in a file name, so entries never collide with real files. A plain "path.ay" plays the file's first song.
const TInt KAySongSuffixMax = 4;          // "?256"
const TInt KAyPlayerHeap = 80 * 1024;     // AyPlayer (about 66 KB) plus working room, a heap ceiling

inline TInt TrackSong(const TDesC& entry)
    {
    const TInt mark = entry.LocateReverse('?');
    if (mark < 3 || entry.Length() - mark < 2 || entry.Length() - mark > 4)
        return 0;
    if (entry.Left(mark).Right(3).CompareF(_L(".ay")) != 0)
        return 0;
    TInt song = 0;
    for (TInt i = mark + 1; i < entry.Length(); ++i)
        {
        if (entry[i] < '0' || entry[i] > '9')
            return 0;
        song = song * 10 + (entry[i] - '0');
        }
    return song > 0 && song <= 256 ? song : 0;
    }

// The file path of an entry, without the song suffix.
inline TPtrC TrackFile(const TDesC& entry)
    {
    return TrackSong(entry) ? entry.Left(entry.LocateReverse('?')) : TPtrC(entry);
    }

// Display name: "name.ay" or "name.ay [N]".
inline void TrackLabel(const TDesC& entry, TDes& label)
    {
    const TPtrC file = TrackFile(entry);
    TParsePtrC parsed(file);
    label.Copy(parsed.NameAndExt().Left(Min(parsed.NameAndExt().Length(), label.MaxLength())));
    const TInt song = TrackSong(entry);
    if (song && label.Length() + 6 <= label.MaxLength())
        {
        label.Append(_L(" ["));
        label.AppendNum(song);
        label.Append(']');
        }
    }

inline TTrackFormat TrackFormat(const TDesC& entry)
    {
    const TPtrC name = TrackFile(entry);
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
    if (name.Length() >= 3 && name.Right(3).CompareF(_L(".ay")) == 0)
        return EAy;
    return EUnsupported;
    }

#endif
