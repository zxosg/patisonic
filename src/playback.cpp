#include "stc.h"
#include "ay_player.h"
#include "sqt.h"
#include "playback.h"
#include <d32snd.h>
#include "vtx_engine.h"
#include "pt3.h"
#include "mod.h"
#include "audio_output.h"

void TPlayback::ChangeVolume(TInt direction)
    {
    const TInt level = iVolume + direction * 2;
    iVolume = Max(0, Min(100, level));
    }

static void Checkpoint(RFile& log, const TDesC8& text)
    {
    if (log.SubSessionHandle())
        {
        log.Write(text);
        log.Flush();
        }
    }

template <class Player>
bool ReadSample(void* player, AudioSample& sample)
    {
    return static_cast<Player*>(player)->next(sample);
    }

static void SetDriverReferenceVolume(RDevSound& sound, TSoundCaps& caps, RFile& log)
    {
    TSoundConfig config;
    sound.Config(config);
    const TUint modes = caps().iVolume;
    if ((modes & KCapsVolumeByValue) && caps().iMaxVolume > 0)
        {
        config().iVolume = EVolumeByValue;
        config().iVolumeValue = caps().iMaxVolume;
        }
    else
        {
        if (modes & KCapsVolumeLoud)
            config().iVolume = EVolumeLoud;
        else if (modes & KCapsVolumeMedium)
            config().iVolume = EVolumeMedium;
        else if (modes & KCapsVolumeSoft)
            config().iVolume = EVolumeSoft;
        else
            return;
        }
    const TInt error = sound.SetConfig(config);
    TBuf8<96> line;
    line.Format(_L8("Driver reference volume mode %d value %d result %d\r\n"),
                TInt(config().iVolume), config().iVolumeValue, error);
    Checkpoint(log, line);
    }

static TPtrC8 ChipName(PsgChip chip)
    {
    if (chip == KPsgChipYm2149) return _L8("YM2149");
    if (chip == KPsgChipAy) return _L8("AY-3-8910/8912");
    return _L8("unknown");
    }

static void PublishPsg(RFile& log, TPlayback& state, const Ay38912& psg)
    {
    const PsgConfiguration& config = psg.configuration();
    const TUint status = psgStatusWord(config);
    if (state.iActivePsg == status) return;
    state.iActivePsg = status;
    const TPtrC8 reasons[] = {_L8("override"), _L8("metadata"), _L8("machine"),
                            _L8("convention"), _L8("fallback")};
    const TPtrC8 chip = ChipName(config.effective);
    const TPtrC8 requested = config.requested == KPsgChipUnknown ? _L8("auto") : ChipName(config.requested);
    const TPtrC8 detected = ChipName(config.detected);
    const TPtrC8 inferred = ChipName(config.inferred);
    const TPtrC8 clock = config.clockOverridden ? _L8("override") : _L8("auto");
    TBuf8<160> line;
    line.Format(_L8("PSG %S | %u Hz (%S) | %S; requested %S; detected %S; inferred %S\r\n"),
                &chip, config.clockHz, &clock, &reasons[config.reason], &requested, &detected, &inferred);
    Checkpoint(log, line);
    }

static TInt PlayTrack(RFile& log, void* player, NextSample next,
                      TPlayback& state, TInt chunkLimit = 0, Ay38912* psg = 0, GainRamp* beeper = 0)
    {
    RDevSound sound;
    TInt error = sound.Open();
    if (error != KErrNone)
        return error;

    TSoundCaps caps;
    sound.Caps(caps);
    if (!(caps().iService & KCapsPlayAlawDataAvailable))
        {
        sound.Close();
        return KErrNotSupported;
        }

    const TInt KChunk = KAlawSamplesPerSecond / 20;
    TSoundConfig config;
    sound.Config(config);
    TBuf8<112> details;
    details.Format(_L8("Volume caps %x max %d initial mode %d value %d\r\n"),
                   caps().iVolume, caps().iMaxVolume, TInt(config().iVolume), config().iVolumeValue);
    Checkpoint(log, details);
    config().iAlawBufferSize = 4 * KChunk;
    error = sound.SetConfig(config);
    if (error == KErrNone)
        {
        // Keep the coarse hardware gain fixed and attenuate PCM before A-law encoding.
        SetDriverReferenceVolume(sound, caps, log);
        error = sound.PreparePlayAlawBuffer();
        }
    if (error != KErrNone)
        {
        sound.Close();
        return error;
        }

    RTimer timer;
    error = timer.CreateLocal();
    if (error != KErrNone)
        {
        sound.Close();
        return error;
        }

    Checkpoint(log, state.iFiltered ? _L8("Filtered audio\r\n") : _L8("Direct audio\r\n"));
    AudioOutput output(player, next, state.iFiltered, gainForPercent(state.Percent()));
    if (psg)
        {
        psg->gain().reset(gainForPercent(state.iAyVolume));
        PublishPsg(log, state, *psg);
        }
    if (beeper) beeper->reset(gainForPercent(state.iBeeperVolume));
    TInt chunk = 0;
    TInt largestBlock = 0;
    TInt minimumFree = User::Heap().Available(largestBlock);
    TUint longestRender = 0, longestWait = 0;
    while (state.iAction != EStopAudio && (chunkLimit == 0 || chunk < chunkLimit))
        {
        if (state.iAction == EPauseAudio)
            {
            // Stop producing samples while the already queued hardware buffer drains.
            state.iPaused = ETrue;
            User::After(25000);
            continue;
            }
        state.iPaused = EFalse;
        const unsigned masterGain = gainForPercent(state.Percent());
        if (psg) psg->gain().setTarget(gainForPercent(state.iAyVolume));
        if (beeper) beeper->setTarget(gainForPercent(state.iBeeperVolume));
        const TUint renderStart = User::TickCount();
        TBuf8<KChunk> audio;
        Byte encoded;
        while (audio.Length() < KChunk && output.next(encoded, masterGain))
            audio.Append(encoded);
        if (audio.Length() == 0)
            break;
        while (audio.Length() < KChunk)
            audio.Append(TUint8(KAlawSilence));

        const TUint waitStart = User::TickCount();
        const TUint render = waitStart - renderStart;
        if (render > longestRender)
            longestRender = render;
        if (psg) PublishPsg(log, state, *psg);
        ++chunk;
        state.iElapsedSeconds = (chunk * 50) / 1000;
        TRequestStatus playback, deadline;
        sound.PlayAlawData(playback, audio);
        timer.After(deadline, 2000000);
        User::WaitForRequest(playback, deadline);
        if (playback == KRequestPending)
            {
            sound.PlayCancel();
            User::WaitForRequest(playback);
            error = KErrTimedOut;
            }
        else
            error = playback.Int();

        timer.Cancel();
        User::WaitForRequest(deadline);
        const TUint wait = User::TickCount() - waitStart;
        if (wait > longestWait)
            longestWait = wait;
        if (error != KErrNone)
            {
            TBuf8<80> failure;
            failure.Format(_L8("Sound request failed at %d s: %d\r\n"),
                           TInt(state.iElapsedSeconds), error);
            Checkpoint(log, failure);
            break;
            }
        if (chunk % 20 == 0)
            {
            const TInt freeBytes = User::Heap().Available(largestBlock);
            if (freeBytes < minimumFree) minimumFree = freeBytes;
            if (chunk % 600 == 0)
                {
                TBuf8<128> progress;
                progress.Format(_L8("Playback %d s: heap free %d min %d largest %d; max render %u wait %u ticks\r\n"),
                    TInt(state.iElapsedSeconds), freeBytes, minimumFree, largestBlock,
                    longestRender, longestWait);
                Checkpoint(log, progress);
                }
            }
        }

    if (state.iAction == EStopAudio)
        {
        sound.PlayCancel();
        sound.FlushPlayBuffer();
        Checkpoint(log, _L8("Stopped\r\n"));
        }
    else if (error == KErrNone)
        {
        for (TInt i = 0; i < 12 && state.iAction != EStopAudio; ++i)
            User::After(25000);
        }
    state.iPaused = EFalse;
    timer.Close();
    sound.Close();
    TBuf8<112> timing;
    timing.Format(_L8("Chunks %d; max render %u; max wait %u ticks; volume %d%%\r\n"),
                  chunk, longestRender, longestWait, state.Percent());
    Checkpoint(log, timing);
    return error;
    }

static TInt ReadTrack(RFs& fs, const TDesC& path, unsigned maximum, HBufC8*& input)
    {
    RFile file;
    TInt error = file.Open(fs, path, EFileRead | EFileShareReadersOnly);
    if (error != KErrNone)
        return error;

    TInt size = 0;
    error = file.Size(size);
    if (error == KErrNone)
        {
        if (size <= 0 || size > TInt(maximum))
            error = KErrCorrupt;
        else if (!(input = HBufC8::New(size)))
            error = KErrNoMemory;
        else
            {
            TPtr8 bytes = input->Des();
            error = file.Read(bytes);
            if (error == KErrNone && bytes.Length() != size)
                error = KErrCorrupt;
            }
        }
    file.Close();
    return error;
    }

template <class Player>
static TInt PlayPsgTrack(RFile& log, Player& player, TPlayback& state,
                         TInt chunkLimit = 0, GainRamp* beeper = 0)
    {
    return PlayTrack(log, &player, ReadSample<Player>, state, chunkLimit, &player.psg(), beeper);
    }

static TInt PlayVtx(RFile& log, const TDesC8& input, TPlayback& state)
    {
    Checkpoint(log, _L8("Parsing VTX header\r\n"));
    VtxHeader header;
    if (!parseVtx(input.Ptr(), input.Length(), header))
        return KErrCorrupt;
    const unsigned frames = header.registerBytes / 14;
    state.iTotalSeconds = header.rate ? (frames + header.rate / 2) / header.rate : -1;

    Checkpoint(log, _L8("Allocating register buffer\r\n"));
    Byte* registers = static_cast<Byte*>(User::Alloc(header.registerBytes));
    if (!registers)
        return KErrNoMemory;

    Checkpoint(log, _L8("Decoding LH5\r\n"));
    TInt error = KErrCorrupt;
    if (decodeVtx(header, registers))
        {
        Checkpoint(log, _L8("Initializing AY renderer\r\n"));
        VtxPlayer player(header, registers, state.Rate(), state.iChannelLevel, state.iPsgPreferences);
        Checkpoint(log, _L8("Starting sound driver\r\n"));
        error = PlayPsgTrack(log, player, state);
        Checkpoint(log, _L8("Sound driver returned\r\n"));
        }
    User::Free(registers);
    return error;
    }

static TInt PlayYm(RFile& log, const TDesC8& input, TPlayback& state)
    {
    Checkpoint(log, _L8("Reading YM container\r\n"));
    const Byte* data = input.Ptr();
    unsigned size = input.Length(), unpacked = 0;
    const LhaMethod method = inspectLha(data, size, unpacked);
    if (method == LhaInvalid)
        return KErrCorrupt;
    Byte* decoded = 0;
    if (method == LhaLh5)
        {
        decoded = static_cast<Byte*>(User::Alloc(unpacked));
        if (!decoded)
            return KErrNoMemory;
        Checkpoint(log, _L8("Decoding YM LH5\r\n"));
        if (!decodeLh5(data, size, decoded, unpacked))
            {
            User::Free(decoded);
            return KErrCorrupt;
            }
        data = decoded;
        size = unpacked;
        }
    RegisterTrack track;
    TInt error = KErrNotSupported;
    if (parseYm(data, size, track))
        {
        state.iTotalSeconds = track.rate ?
            (track.frames + track.rate / 2) / track.rate : -1;
        VtxPlayer player(track, state.Rate(), state.iChannelLevel, state.iPsgPreferences);
        error = PlayPsgTrack(log, player, state);
        }
    else
        Checkpoint(log, _L8("Unrecognized, truncated or unsupported YM variant\r\n"));
    if (decoded)
        User::Free(decoded);
    return error;
    }

static TInt PlayPt3(RFile& log, const TDesC8& input, TPlayback& state)
    {
    Checkpoint(log, _L8("Parsing PT3 module\r\n"));
    Pt3Module module;
    if (!module.parse(input.Ptr(), input.Length()))
        return KErrCorrupt;
    Pt3Player player(module, state.Rate(), state.iChannelLevel, state.iPsgPreferences);
    const TInt error = PlayPsgTrack(log, player, state);
    return (error == KErrNone && player.failed()) ? KErrCorrupt : error;
    }

static TInt PlayMod(RFile& log, const TDesC8& input, TPlayback& state)
    {
    Checkpoint(log, _L8("Parsing four-channel M.K. MOD\r\n"));
    ModPlayer player;
    player.setChannelLevels(state.iChannelLevel);
    if (!player.open(input.Ptr(), input.Length(), state.Rate()))
        return KErrCorrupt;
    // A module may contain a backward position jump and play indefinitely.
    const TInt KMaximumChunks = 20 * 60 * 10;
    return PlayTrack(log, &player, ReadSample<ModPlayer>, state, KMaximumChunks);
    }

static TInt PlaySqt(RFile& log, const TDesC8& input, TPlayback& state)
    {
    if (input.Length() >= 16 && input.Right(4).Compare(_L8("02TS")) == 0)
        {
        Checkpoint(log, _L8("Dual-chip Turbo Sound SQT unsupported\r\n"));
        return KErrNotSupported;
        }
    SqtModule module;
    if (!module.open(input.Ptr(), input.Length()))
        return KErrCorrupt;
    SqtPlayer player(module, state.Rate(), state.iChannelLevel, state.iPsgPreferences);
    return PlayPsgTrack(log, player, state, 20 * 60 * 10);
    }

static TInt PlayStc(RFile& log, const TDesC8& input, TPlayback& state)
    {
    Checkpoint(log, _L8("Parsing Sound Tracker STC\r\n"));
    StcPlayer player;
    if (!player.open(input.Ptr(), input.Length(), state.Rate(), state.iChannelLevel, state.iPsgPreferences))
        return KErrCorrupt;
    const TInt error = PlayPsgTrack(log, player, state);
    return error == KErrNone && player.failed() ? KErrCorrupt : error;
    }

static TInt PlayAy(RFile& log, const TDesC8& input, TPlayback& state)
    {
    Checkpoint(log, _L8("Parsing ZXAYEMUL\r\n"));
    // The player owns a 64 KB Z80 image: keep it on the heap and construct it in place.
    typedef char HeapCeilingCoversPlayer[sizeof(AyPlayer) + 4096 <= KAyPlayerHeap ? 1 : -1];
    TAny* memory = User::Alloc(sizeof(AyPlayer));
    if (!memory)
        return KErrNoMemory;
    AyPlayer* player = new(memory) AyPlayer;
    const TInt song = TrackSong(state.iPath);
    TInt error = KErrCorrupt;
    if (player->open(input.Ptr(), input.Length(), state.Rate(), state.iChannelLevel,
                     song ? Word(song - 1) : kAyDefaultSong, state.iPsgPreferences))
        {
        state.iTotalSeconds = player->lengthFrames() ? (player->lengthFrames() + 25) / 50 : -1;
        error = PlayPsgTrack(log, *player, state, 0, &player->beeperGain());
        }
    player->~AyPlayer();
    User::Free(memory);
    return error;
    }

TInt PlaybackThread(TAny* pointer)
    {
    TPlayback& state = *static_cast<TPlayback*>(pointer);
    CTrapCleanup* cleanup = CTrapCleanup::New();
    if (!cleanup)
        return KErrNoMemory;

    RFs fs;
    TInt error = fs.Connect();
    if (error == KErrNone)
        {
        RFile log;
        log.Replace(fs, _L("C:\\netbook-player.log"), EFileWrite);
        Checkpoint(log, _L8("Opening track\r\n"));
        const TTrackFormat format = TrackFormat(state.iPath);
        const TPtrC file = TrackFile(state.iPath);
        typedef TInt (*PlayFormat)(RFile&, const TDesC8&, TPlayback&);
        const PlayFormat players[] = {PlayVtx, PlayYm, PlayPt3, PlayMod, PlaySqt, PlayStc, PlayAy};
        const unsigned maximum = format == EMod ? ModPlayer::MaximumFileBytes : MaxVtxFile;
        HBufC8* input = 0;
        error = format == EUnsupported ? KErrNotSupported :
            ReadTrack(fs, file, maximum, input);
        if (error == KErrNone && state.iAction != EStopAudio)
            error = players[format](log, *input, state);
        TBuf8<32> result;
        result.Format(_L8("Result: %d\r\n"), error);
        Checkpoint(log, result);
        delete input;
        log.Close();
        fs.Close();
        }
    delete cleanup;
    state.iCompleted = error == KErrNone && state.iAction == EPlayAudio;
    return error;
    }
