# PatiSonic

PatiSonic is a compact tracker and chiptune player for ARM Psion netBooks running EPOC32 Release 5, by Omega / Patisoners.

## Install

Download the SIS from [Releases](https://github.com/zxosg/patisonic/releases), transfer it to your netBook, and open it. If an upgrade reports **Not Found**, close PatiSonic, remove the old version in **Control Panel → Add/remove**, and retry. The player starts from Extras.

**Upgrading from 0.4.0 or 0.4.1:** remove the old PatiSonic package through
Add/remove before installing the current version. The new package installs `PatiSonic.app`,
`PatiSonic.rsc`, and `PatiSonic.aif` in `\System\Apps\PatiSonic\`.

File recognition is an optional preview in `PATI-REC.SIS`. Install it only
after installing the player. Opening a supported music file from System
starts playback. The recognizer checks the suffix while browsing and looks up
PatiSonic only when opening a file. If browsing slows again, remove
**PatiSonic File Recognizer** via Add/remove.

## Playback and playlists

- Supports VTX, YM3/YM3b and basic YM5/YM6, PT3, single-chip SQT, compiled STC, and four-channel `M.K.` MOD.
- MOD supports the common pitch, vibrato and volume effects. Many extended `Exx` commands remain unsupported. Turbo Sound SQT and YM digi-drums and timer effects are unsupported.
- **Ctrl+O** opens a file. **Ctrl+L** opens the playlist. Add folders or files, search by filename or extension, and load or save M3U playlists. **Delete** removes entries from the queue.
- **Up/Down** adjust native playback volume by two percentage points. At zero, the player outputs silence. **Ctrl+F** switches the audio filter while stopped. **Ctrl+E** exits.
- Playback diagnostics are saved to `C:\netbook-player.log`. Copy the log before starting another track if reporting a playback problem.

## Repository layout

- `src/` contains the app, recognizer, audio engine, and tracker decoders.
- `epoc/` contains Eikon resources, export definitions, and the SIS package definition.
- `tools/` contains the build and icon generators.

## Build

Use an ER5 SDK environment with `EPOCROOT` set to the SDK root, ARM EPOC GNU tools on PATH, `petran`, Wine32, and Python 3. Run this from the source directory in that environment:

```sh
bash tools/build.sh
tar -xf patisonic-build.tar
```

The archive contains `netbook-music.sis`, the optional `patisonic-rec.sis`, and the compiled components. Application UID `0x0F4E4250`; recognizer UID `0x0F4E4251`.

## Credits

Omega / Patisoners 2026. AY, tracker and decompression code includes adaptations from [QL32](https://github.com/zxosg/ql32). The compiled STC implementation used the [ZXTune format code](https://github.com/vitamin-caig/zxtune/blob/develop/src/formats/chiptune/aym/soundtracker_compiled.cpp) as a reference. PatiSonic uses Eikon and the ER5 RDevSound API.
