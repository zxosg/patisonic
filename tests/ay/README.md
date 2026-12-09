# AY parser / machine host tests (Phase 3)

Not packaged and not part of the app build. All targets run in this directory.

- `make test [CORPUS=dir]` — parser limits, machine behaviour (Spectrum and CPC decode), mutation tests, zero-allocation test.
- `make sanitize [CORPUS=dir]` — same under ASAN/UBSAN (the parser acceptance run). `CORPUS` is a directory of `.ay` files kept locally (not committed).
- `build/ay_trace file.ay [song] [frames]` — prints `F n clock` (frame interrupt) and `W clock reg value` (AY data write) lines; clocks are CPU T-states from song start.
- `make oracle GME_DIR=<game-music-emu checkout> CORPUS=dir [FRAMES=500]` — builds a patched copy of GME (LGPL, not vendored; built in a temp dir) and compares per-frame ordered register writes with `ay_trace` for each file (`compare.py`). Per-write time offsets are reported as `maxdev` (T-states); see docs/AY_IMPLEMENTATION.md for the explained deviations.
