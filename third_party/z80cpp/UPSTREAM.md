# z80cpp: provenance

This directory holds a Z80 CPU core taken from the `z80cpp` copy vendored in ZXMetalCircle, plus a mechanical port
of it to the EPOC32 R5 GCC 3.0 toolchain. It is licensed **GPL-3.0-only** (see `COPYING`). The rest of PatiSonic is
MIT as files; binaries that include this directory are distributed under GPL-3.0 (see `../../THIRD_PARTY_NOTICES.md`).

## Baseline (the files in `upstream/`, byte for byte)

| | |
|---|---|
| Repository | https://github.com/shaeon/ZXMetalCircle |
| Path | `third_party/z80cpp/{z80.cpp, z80.h, z80operations.h}` |
| Commit | `bff37d3074d952877436d333e6b8f679b228442e` ("Versión 1.13 (dev en main)", 2026-12-02) |
| Retrieved | 2026-12-09 |
| SHA-256 | `z80.cpp` c821bc96...08dd69, `z80.h` 406ff2a2...c384, `z80operations.h` d3433eb5...d750 (full values: `sha256sum upstream/*`) |

`COPYING` is the GPL-3.0 text from the same ZXMetalCircle commit (`LICENSE`).

## Chain of origin

1. José Luis Sánchez, Java `Z80Core` (https://github.com/jsanchezv/Z80Core), commit
   `c4f267e3564fa89bd88fd2d1d322f4d6b0069dbd` is the one named in the file headers. Copyright 2008-2015 José Luis
   Sánchez; `LICENSE.md` there is GPLv3.
2. "dddddd" (deesix): C++ conversion, `jsanchezv/z80cpp` v1.0.0 (13/02/2017), file headers say "GPL 3".
   Upstream HEAD inspected: `2b276f0e471fa5b7f57926dc3aa3683a7f05adf5` (2024-02-07).
3. ZXMetalCircle: vendored copy with two changes relative to upstream HEAD:
   (a) `Z80operations::execDone()` is always present and non-pure (upstream guards it with `WITH_EXEC_DONE`);
   (b) two added `lastFlagQ = false;` lines (Q-register behaviour after DD/FD-prefixed instructions), described by
   ZXMetalCircle as a fix by its author. (b) is not in upstream HEAD. The baseline already contains upstream's later
   INxR/OUTxR WZ fixes. This was established by a full diff on 2026-12-09 (see `docs/AY_IMPLEMENTATION.md`, 2.2).

## Licence statement

* File headers: "GPL 3" (no "or later"). The core is treated as **GPL-3.0-only**; do not write "or later".
* `jsanchezv/z80cpp` has no `LICENSE` file of its own; the grant is in the headers and in the `Z80Core`
  repository (`LICENSE.md`, GPLv3). ZXMetalCircle is GPL-3.0.
* No relicensing was requested from the author.

## Our modifications

None to `upstream/`. The ported files (`z80_types.h`, `z80.h`, `z80.cpp`, `z80operations.h`) are generated from
`upstream/` by `tools/port-z80cpp.py`; every transformation is listed in `PORTING.md`. Do not edit the generated files by hand.

## Not included

Circle and Raspberry Pi code, ZXMetalCircle's Spectrum/ULA/tape/graphics code, and the upstream example and CMake files.
