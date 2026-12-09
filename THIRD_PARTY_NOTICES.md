# Third-party notices

PatiSonic's own source files are MIT-licensed (see `LICENSE`). **Binaries (SIS, `.app`) that include
`third_party/z80cpp` are distributed under the GNU General Public License, version 3 (GPL-3.0).** The corresponding
source is this repository at the tag of the release: https://github.com/zxosg/patisonic

## Bundled code

- **z80cpp (Z80 CPU core)**, `third_party/z80cpp/`. GPL-3.0-only. Copyright 2008-2015 José Luis Sánchez (Z80Core);
  C++ conversion by "dddddd" (deesix); vendored and adjusted in ZXMetalCircle
  (https://github.com/shaeon/ZXMetalCircle, commit `bff37d3074d952877436d333e6b8f679b228442e`). PatiSonic compiles a
  mechanical port of it for the EPOC32 R5 toolchain; provenance and every change are in
  `third_party/z80cpp/UPSTREAM.md` and `PORTING.md`. Licence text: `third_party/z80cpp/COPYING`.
- **QL/32 music engines** (AY synthesiser, VTX, YM, PT3, SQT, MOD loaders and players, and the LH5 decoder).
  Copyright QL/32 contributors, MIT licence (https://github.com/zxosg/ql32, `LICENSE`). Adapted into `src/`.
- **lh5.cpp (LH5 decoder).** Owner attestation (confirmed by the owner, 2026-12-09): "`src/lh5.cpp` was written by the QL/32 project owner for VTX playback, added in QL/32 commit `add03ee`,
  and later reused for compressed YM. It contains no code copied from libayemu, ST-Sound/LzhLib or any other LHA
  decoder, to the owner's knowledge. It is licensed MIT like the rest of QL/32." Evidence: `docs/AY_IMPLEMENTATION.md`
  section 10.0.2. Planned check: a differential test of the decoder against an independent LH5 implementation.
- **Icons and artwork** in `assets/`: made by the project owner; same licence as PatiSonic's sources.

## Linking permission for the ER5 runtime

Additional permission under GNU GPL version 3 section 7, granted by the owner for PatiSonic's **own** code (all files
outside `third_party/`): you may convey a combined work that links this code with the Symbian EPOC32 R5 runtime and SDK
import libraries and entry stub (`edll.o`, import libraries), and the permission applies to that linking only. It is
not granted for `third_party/z80cpp/`, whose authors have not given it. If you modify the code you may remove this
permission from your version.

## ER5 SDK and platform

PatiSonic is built with the Symbian EPOC Release 5 C++ SDK, which is not distributed with PatiSonic and is obtained
under its own licence. The binaries contain only the SDK's DLL entry stub (`edll.o`) and import thunks that bind to
the system DLLs on the device (Eikon, RDevSound and others, which are part of the device ROM and are not
redistributed here). "This product includes software licensed from Symbian Ltd (c) Symbian Ltd 1998-9." Symbian's
name and logos are not used for marketing. Nothing in this repository grants rights to SDK material.

## Behavioural and format references (no code copied)

- **ZXTune**, Vitamin/CAIG, https://github.com/vitamin-caig/zxtune (LGPL-3.0). AY/YM and STC behaviour and
  format description reference only.
- **ST-Sound**, Arnaud Carré, https://github.com/arnaud-carre/StSound (MIT, copyright 2021 Arnaud Carré). YM playback
  reference only.
- **OpenMPT/libopenmpt**, https://github.com/OpenMPT/openmpt (BSD-3-Clause). Used only to compare MOD effect behaviour.
- **ProTracker 3 / Vortex Tracker II and SQ-Tracker / Ay_Emul**, Sergey V. Bulba,
  https://bulba.untergrund.net/main_e.htm. Format and behaviour reference only.
- **Game Music Emu** (LGPL-2.1) and the **ZXAYEMUL** format description: behavioural and format references for the
  planned `.ay` player. No code copied.
- **libayemu** (GPL-2.0): evaluated by QL/32, not used; no code copied or linked.

## Development-time test inputs (not shipped, not linked)

- **zexdoc/zexall** (`tests/z80/data/`), Frank D. Cringle, GPL-2.0-or-later. Z80 exerciser binaries, host tests only.
- **SingleStepTests/z80**, MIT. Fetched on demand for host tests, not vendored.

## Music files

No music files are bundled. A file's format does not grant permission to redistribute the composition.

## No warranty

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GPL-3.0 (`third_party/z80cpp/COPYING`).
