# PatiSonic

PatiSonic is a compact tracker and chiptune player for ARM Psion netBooks running EPOC32 Release 5, by Omega / Patisoners.

## Install

Download the SIS for the version you want from [Releases](https://github.com/zxosg/patisonic/releases), transfer it to your netBook, and open it. Start PatiSonic from **Extras**, or open a supported music file from **System** to start playback directly.

The SIS installs the app under `\System\Apps\PatiSonic\` and the recognizer under `\System\Recogs\`. The recognizer selects files by extension. The player validates their contents when playback starts.

Before upgrading from 0.4.0 or 0.4.1, remove the old PatiSonic package through **Control Panel → Add/remove**. If you installed **PatiSonic File Recognizer** as a separate package, remove it before installing a combined release (0.4.5 or later). If another upgrade reports **Not Found**, close PatiSonic, remove the old app package, and retry.

## Playback and playlists

- Supports VTX, YM3/YM3b and basic YM5/YM6, PT3, single-chip SQT, compiled STC, ZXAYEMUL `.ay` (Z80 program playback; each song of a multi-song file is its own queue entry, shown as `file.ay?N`; playback fades out over 2 s after the declared length), and four-channel `M.K.` MOD up to 512 KiB. MOD and SQT playback have a 10-minute limit.
- MOD supports common pitch, vibrato and volume effects, plus fine slides, pattern loops and delay, note cut and delay, and retrigger. Other extended `Exx` commands remain unsupported. YM digi-drums and timer effects are unsupported.
- **O** opens a track, **L** shows the playlist, and **N/P** select the next/previous track. **Ctrl+F** searches the playlist. **Ctrl+O** and **Ctrl+L** are aliases for O and L. Load or save M3U playlists from **File**. Loading is available while stopped.
- Inside the playlist, **Ctrl+Shift+I** opens the system folder selector and adds that folder’s supported tracks. **Ctrl+I** adds a file, **Ctrl+F** searches, and **Delete** removes the selected queue entry and leaves the music file on disk. A letter jumps forward to the next visible title with that initial. **Enter** selects the highlighted track and **Esc** cancels. The queue holds up to 1,024 entries.
- **Space** plays or pauses, **Esc** stops, **M** or **Ctrl+U** toggles mute, and **Up/Down** adjust digital master volume by two percentage points. **Settings → Audio filter** changes the filtering mode while stopped. **Ctrl+Shift+T** toggles Always on top. **Ctrl+E** exits.
- Shuffle visits every queued entry once per cycle during automatic advance and Next. Previous retraces playback history, and Next follows that history forward before drawing a new track. Selecting a track directly can revisit it, and changing the queue starts a new shuffle cycle.
- **Settings → Mixer profiles** offers Balanced (default), Spectrum 128K, Fuse-inspired, AY only, and Beeper only. Choose **Custom...** to set independent PSG and Spectrum beeper levels from 0 to 100%. The PSG setting applies to every track using the shared AY hardware. The beeper follows the emulated Z80’s port-write timing.
- **Settings → Sound chip** selects Automatic, AY-3-8910/8912, or YM2149 and sets the Automatic fallback. **Settings → PSG clock** independently selects Automatic or a clock preset. Changes apply when playback next starts. **File → PSG properties...** shows the effective chip and clock during playback.
- A normal exit saves the full queue, selected track, search, scroll position, master volume, mixer levels, PSG preferences, filter, and shuffle setting. Launch restores the session without starting playback. Shuffle history starts fresh each session.
- **Settings → Always on top** keeps the player visible while another app has focus. Tap the floating player to return keyboard and menu focus to PatiSonic. The setting is off by default and is saved on exit.
- Playback diagnostics are saved to `C:\netbook-player.log`. Copy the log before starting another track if reporting a playback problem.

See the [release roadmap](docs/ROADMAP.md) and [PSG verification and YM limitations](docs/PSG_MODELS.md).

## Repository layout

- `src/` contains the app, recognizer, audio engine, and tracker decoders.
- `epoc/` contains Eikon resources, export definitions, and the SIS package definition.
- `tools/` contains the build and icon generators.
- `third_party/z80cpp/` holds the GPL-3.0 Z80 core (not used by the player yet) and its port to the ER5 toolchain.
- `assets/icons/` contains the artwork and the five icon and mask pairs used by the build.

## Build

Use an ER5 SDK environment with `EPOCROOT` set to the SDK root, ARM EPOC GNU tools on PATH, `petran`, Wine32, and Python 3. Run these commands from the repository root in that environment.

```sh
bash tools/build.sh
tar -xf patisonic-build.tar
```

The archive contains `netbook-music.sis`, which bundles the app and recognizer, plus the compiled components. The application UID is `0x0F4E4250`, and the recognizer UID is `0x0F4E4251`. The build uses the checked-in icon bitmaps. To regenerate them from the PNG artwork, run `python3 tools/make-icons.py` with FFmpeg on PATH.

## Licence

PatiSonic's own source files are MIT-licensed (`LICENSE`). `third_party/z80cpp/` is GPL-3.0-only, so **release binaries (SIS, `.app`) that include it are distributed under the GNU General Public License, version 3**, with no warranty. The corresponding source for each release is this repository at the release tag: https://github.com/zxosg/patisonic. The build needs the ER5 C++ SDK, which is not distributed here and is obtained under its own licence. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for all notices, including the GPLv3 section 7 permission to link PatiSonic's own code with the ER5 runtime.

## Credits

Omega / Patisoners 2026. AY, tracker and decompression code includes adaptations from [QL32](https://github.com/zxosg/ql32), which is MIT-licensed. The compiled STC implementation used the [ZXTune format code](https://github.com/vitamin-caig/zxtune/blob/develop/src/formats/chiptune/aym/soundtracker_compiled.cpp) as a reference. PatiSonic uses Eikon and the ER5 RDevSound API. This product includes software licensed from Symbian Ltd (c) Symbian Ltd 1998-9.

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for attribution and licence notices.

## Backlog

- Dual-chip Turbo Sound SQT playback.
