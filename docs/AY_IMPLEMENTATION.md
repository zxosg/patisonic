# ZXAYEMUL (.AY) support and the shared EPOC32 Z80 core — architecture and plan

Status: **PLAN ONLY — for review. No source, build or packaging files are changed by this document.**
Scope: introduce `.ay` playback in PatiSonic on top of a reusable, hardware-independent Z80 CPU library that a
future full ZX Spectrum emulator for EPOC32 R5 can share.

Evidence in this document is tagged **[measured]** (observed during this analysis), **[read]** (from source/docs
inspected) or **[estimate]** (not measured; must be confirmed by the benchmarks in section 9).

---------------------------------------------------------------------------------------------------------------

## 0. Executive summary and decision gates

1. **Licensing (Q1 resolved: option A).** The baseline (z80cpp, vendored in ZXMetalCircle) is **GPL-3.0**.
   PatiSonic sources are **MIT**. The project owner decided to accept GPL-3.0 for distributed binaries ("I keep it
   open source forever. No issue with that. A"); no relicence request will be made. The remaining licence check
   is Q1b (compatibility of QL32-derived and other bundled code with a GPL-3.0 binary); see section 2.3.
2. **The core is portable to GCC 3.0 with a small, mechanical, behaviour-neutral port.** A mechanically ported
   `z80.cpp` was compiled with the real ER5 compiler through `psion build` using the production flags
   (`-O2 -march=armv4t -mapcs-32 -mshort-load-bytes -msoft-float -fno-builtin -fcheck-new -fvtable-thunks -Wall`):
   it builds with no errors and no warnings in ~2 s, producing an 80,550-byte object **[measured]**. It contains
   no division, no floating point and no static/global writable data **[read]**.
3. **One silent hazard**: the stock `z80.h` selects *big-endian* register-pair layout when built with GCC 3.0,
   because `__BYTE_ORDER__`/`__ORDER_BIG_ENDIAN__` are undefined there and `#if 0 == 0` is true **[measured]**.
   This compiles cleanly and then corrupts every register pair at run time. The port must force little-endian
   explicitly and a compile-time self-check must exist (section 3).
4. **AY playback needs no change to the AY synthesis algorithm.** The AY VM produces a per-sample register image
   from timestamped port writes and feeds the existing `Ay38912` + `AudioOutput` pipeline through the same
   `bool next(Sample&)` contract all current players use (section 5, 6).
5. Work is split into 8 phases, each with independent acceptance criteria (section 10). Phases 0–2 are
   host-only; the first EPOC32 artefact appears in Phase 3.

Decision gates (nothing in Phase 1+ starts before these are answered): **Q1b-2/Q1b-5 residual licence items** (Q1 is resolved; gate the first distributed binary), **Q2 upstream baseline
provenance**, **Q3 multi-song UX** (section 11).

---------------------------------------------------------------------------------------------------------------

## 1. Inspection of the PatiSonic repository

### 1.1 Layout and build **[read]**

* Sources are flat in `src/`; `epoc/` holds `netbook.rss/.pkg/.def`, `recognizer.def`. `tools/build.sh` tars
  `src epoc assets/icons tools/make-aif.py` and pipes them to `tools/build-remote.sh` on the ER5 SDK host;
  `build-remote.sh` copies `epoc/*`, icons and `make-aif.py` into `src/`, `cd src`, then compiles a hard-coded
  unit list (`ay38912 lh5 vtx_engine ym pt3 pt3_tables mod sqt stc audio_output playback app recognizer`) one
  `.cpp` at a time with:
  `arm-epoc-pe-g++ -c -nostdinc -I $EPOCROOT/epoc32/include -march=armv4t -mapcs-32 -mshort-load-bytes
  -msoft-float -O2 -fno-builtin -fcheck-new -fvtable-thunks -D__SYMBIAN32__ -D__PSISOFT32__ -D__GCC32__
  -D__EPOC32__ -D__MARM__ -D__DLL__ -DNDEBUG`, and links the app by an explicit object list.
* The same build is mirrored by `psion build --config <cfg> --project-dir .` using
  `/home/omega/Github/psion-toolchain/examples/patisonic/.psioncfg` (`units`, `cxxflags`, `targets[].link`,
  `stage`, `inputs`). `psion doctor` reports SDK, compiler, Wine, PLP, MCP and SSH as operational **[measured]**.
  The toolchain's `verification-status.md` records a live PatiSonic build and on-device playback of all existing
  formats (user-verified, 2026-12-09).
* Consequence: **adding a translation unit requires edits in three places** — `build-remote.sh` (unit list *and*
  link list), `tools/build.sh` tar inputs if a new directory is added, and the psion `.psioncfg` (kept in the
  separate toolchain repo, which this task must not modify; the config change must be handed to its owner or
  kept as a project-local copy, see Q8).
* `-nostdinc` with only `epoc32/include`: **`<stdint.h>`, `<cstdint>` and the whole C++ standard library are
  absent** **[measured]** (`stdint.h: No such file or directory`). Files are compiled as `__DLL__` (the app is a
  `.app` DLL): no writable static data, no global constructors, no exceptions — the existing code already
  respects this and the Z80 design must too.

### 1.2 Audio architecture **[read]**

```
file bytes ─► format parser/player ──► bool next(Sample&)  (one sample @ state.Rate(): 16000 or 8000 Hz)
                                         │ (ReadSample<Player> adapter)
                                         ▼
                              AudioOutput::next(Byte& alaw, gain)
                       (optional Q15 halfband FIR, 2:1 → 8 kHz; ramped gain; soft limiter; A-law encode)
                                         ▼
                 PlayTrack(): 50 ms chunks (KAlawSamplesPerSecond/20) → RDevSound::PlayAlawData
```

* `TPlayback` (playback.h) is the thread state; `PlaybackThread` picks a player by
  `players[format]` — **an array indexed by the `TTrackFormat` enum value** (`track_format.h`), so a new
  enumerator must be inserted before `EUnsupported` *and* in the same position in the array.
* The playback thread is created with 32 KB stack, 16 KB minimum heap and
  `maximum heap = inputLimit + decodeLimit + overhead` (`app.cpp`, ~line 1231). All players are pull-based
  and allocate before `PlayTrack`; nothing allocates in the render loop (PatiSonic logs min free heap per
  30 s).
* AY synthesis: `Ay38912` (`vtx_engine.h`, `ay38912.cpp`; adapted from QL32-mod, behavioural cross-check against
  zxtune, no code copied) renders at **4× oversampling with box filter**, integer/fixed-point phase accumulators
  (`divideWide` replaces libgcc division), 16-entry DAC table, AC-coupling DC removal. Default AY clock 1,773,400 Hz.
  Its input interface is `writeRegisters(const Byte regs[14], bool forceEnvelopeRestart)` plus
  `renderSample()`; per-voice level readout via `channelLevel(v)` feeds the UI meters.
* Existing register-frame players (`VtxPlayer`, used for VTX/YM; PT3/SQT/STC have their own players) show the
  integration pattern: update the register image, then call `renderSample()` once per output sample.
  R13 convention in `VtxPlayer`: `0xFF` means "not written this frame"; `forceEnvelopeRestart` models
  "every R13 write restarts the envelope".
* Format dispatch is centralised in `track_format.h` (`TrackFormat()` by suffix); `recognizer.cpp` and the
  browser/playlist code in `app.cpp` all call it, so a single new suffix check is enough for recognition and
  file browsing. Remaining hard-coded places: the status text "Choose a VTX, PT3, YM, MOD, SQT or STC file."
  (`app.cpp:967`), the `case EStc: format.Copy(...)` label table (`app.cpp:~771`), `playback.cpp`
  (`players[]`, input size limit `MaxVtxFile` = 256 KB), `README.md`, and the file-type registration in
  `epoc/netbook.rss`/`netbook.pkg` (to be checked at Phase 5; no `.stc`/`.sqt` strings were found in `epoc/`, so
  recognition appears to be code-driven only).

### 1.3 Licence of PatiSonic **[read]**

`LICENSE`: MIT, "Copyright (c) 2026 Omega / Patisoners". Existing third-party notice policy: README links
the QL32 third-party notices and `ay38912.cpp` states that zxtune (LGPL-3.0) was a behaviour reference only.
The same "behaviour reference only, no code copied" rule is applied below to Game Music Emu (LGPL-2.1).

---------------------------------------------------------------------------------------------------------------

## 2. Inspection of z80cpp (ZXMetalCircle vendored copy), upstream, licensing

### 2.1 What exists **[read]**

| Item | Finding |
|---|---|
| Vendored location | `ZXMetalCircle/third_party/z80cpp/{z80.cpp (5467 lines), z80.h (523), z80operations.h (47), README.md}`; ZXMetalCircle commit inspected: `bff37d3074d952877436d333e6b8f679b228442e` ("Versión 1.13") |
| Origin | `jsanchezv/z80cpp` (C++ port by "dddddd / deesix" of José Luis Sánchez's Java `Z80Core`, commit `c4f267e…`, header says "GPL 3", v1.0.0 13/02/2017). Upstream `jsanchezv/z80cpp` inspected at `2b276f0e471fa5b7f57926dc3aa3683a7f05adf5` (2024-02-07) |
| Features | Full documented + undocumented instruction set, flags bits 3/5, MEMPTR/WZ, Q-register behaviour for SCF/CCF, strict M-cycle ordering of bus calls, timing fully externalised into bus callbacks |
| ZXMetalCircle's own changes vs upstream HEAD (full diff reviewed) | (a) `Z80operations::execDone()` is always present and non-pure (upstream guards it with `WITH_EXEC_DONE` and makes it pure); (b) two added `lastFlagQ = false;` lines (z80.cpp lines ~2255 and ~2451: the Q flag after DD/FD-prefixed ops, "a fix by its author" per ZXMetalCircle README). No other code differences. (b) is **not** in upstream HEAD |
| Dependencies | `<cstdint>` only. No Circle, no Raspberry Pi code; the Circle-related `third_party/compat/cstdint` shim is ZXMetalCircle's, not part of the core |
| State | All lookup tables (4 × 256 B flag tables) are **instance members**, built by the constructor; there are no statics, no heap use, no I/O |
| Hot-path style | `Z80::execute()` = one instruction (or one prefix byte) per call; returns nothing; the clock lives entirely in the bus object |
| Host correctness **[measured]** | Upstream's own example (`example/z80sim.cpp`, CP/M shim) built with g++ 15 `-O2 -std=c++14` ran `zexall.bin` to completion: 46,734,977,231 T-states emulated in 72.5 s (≈ 645 MT/s on this host); the tail of the log (last ~40 tests) is all `OK`. The full log was not archived; Phase 2 re-runs and archives it |

### 2.2 Upstream differences summary

The full diff of the vendored files against upstream HEAD shows only the three differences listed above, i.e. the
vendored copy already contains upstream's later INxR/OUTxR WZ fixes (`4c9d797`, `33f946e`) and adds the Q fix.
Recommendation: **take the vendored ZXMetalCircle copy at the recorded commit** as the baseline (it is the one the
architecture decision names and is a strict superset of upstream HEAD in fixes). Record all three commit ids
(ZXMetalCircle `bff37d3…`, upstream `2b276f0…`, Z80Core `c4f267e…`) in `UPSTREAM.md` (section 3.3).

### 2.3 Licensing analysis (blocking)

| Component | Licence | Note |
|---|---|---|
| ZXMetalCircle | GPL-3.0 (`LICENSE`; README: v3 required because Circle and z80cpp are GPL-3) | Only the CPU files would be extracted; the rest is not needed |
| z80cpp / Z80Core | GPL-3.0 per file headers ("GPL 3"); `Z80Core/LICENSE.md` = GPLv3, © 2008–2015 José Luis Sánchez | **`jsanchezv/z80cpp` contains no `LICENSE` file** and GitHub reports no SPDX licence **[measured]**; the grant exists only in the file headers and in the Z80Core repository. It does not say "or later" — treat as **GPL-3.0-only** |
| PatiSonic | MIT | |
| Game Music Emu (reference only) | LGPL-2.1 | `Ay_Emu.cpp`/`Ay_Cpu.cpp` headers; **no code copied**; behaviours documented from reading |
| ZXAYEMUL format spec | facts about a file format | No code; cite spec/author in docs |

Consequences:

* MIT code can be combined with GPL-3.0 code, but the **combined work that is distributed (the SIS/`.app`)
  must be licensed and offered under GPL-3.0** (source offer, notices, no further restrictions). PatiSonic's
  existing MIT source files remain MIT as files, but the product stops being "MIT-only".
* That also forces every other third-party item in the binary to be GPL-3-compatible; the QL32-derived AY code and
  its notices must be re-reviewed (Q1b).
* The CPU library must sit in its **own directory with its own licence file and per-file headers**, never
  interleaved with MIT files, so that the licence boundary is auditable and the future Spectrum emulator can reuse it.
* Constraint check — "Preserve upstream license information": all original headers, the GPL text, and
  provenance (commit ids, authorship chain Sánchez → deesix → ZXMetalCircle) are kept; our modifications are
  documented in-file and in `PORTING.md`.

**Q1 decision (resolved): option A.** Options that were considered:

| | Option | Effect | Cost/risk |
|---|---|---|---|
| A | Accept GPL-3.0 for the distributed binary; keep PatiSonic sources MIT; ship `COPYING` + notices; add "binary is GPL-3.0" to README and SIS notice | Fastest; matches ZXMetalCircle/Circle ecosystem and the planned Spectrum emulator | Distribution obligations (source offer for each release); loses "MIT product" status; recipients get GPL rights |
| B | Ask José Luis Sánchez (jspeccy@gmail.com per upstream README) for a permissive/LGPL licence or dual-licence grant for the C++ port (and the Java original) | Keeps MIT | Needs a reply; may be refused; deesix's port needs the same consent chain; also requires ZXMetalCircle's own Q fix to be clean (it is by the original author per README) |
| C | Choose a permissively-licensed core instead (e.g. floooh/chips `z80.h` zlib, superzazu/z80 MIT) | Keeps MIT | **Contradicts the stated architecture decision** and needs a fresh compat/timing/GCC 3.0 evaluation (C99/C11 single-header cores are likely not GCC 3.0-clean either); listed only as a fallback if A and B are both unacceptable |

Decision: **A** (project owner, who commits to keeping the project open source). B is dropped: no relicence request
is made to the author. C is not pursued. Consequences are turned into Phase 0 deliverables below.
Everything is still written so the core can be swapped without touching the VM (the bus
interface is the stable contract).

---------------------------------------------------------------------------------------------------------------

## 3. GCC 3.0 incompatibilities and the port

### 3.1 Method **[measured]**

Remote compile probes through the toolchain (temporary files under `/tmp`, nothing committed; the device was not
used):
* 28 single-feature probes via `psion sdk compile --file` (flags: production flags minus `-fno-builtin`, with
  `__EXE__` instead of `__DLL__` — irrelevant for these constructs);
* the whole ported core via `psion build` with a throw-away `.psioncfg` using the exact PatiSonic `cxxflags`
  plus `-Wall`. (`psion sdk compile` cannot be used for a 150 KB file: it passes the source through the SSH
  command line and fails with "Argument list too long".)
* Only compilation was probed. **Linking and run-time behaviour on ARM are not yet verified** (undefined libgcc
  symbols such as `__divsi3`/`__modsi3` cannot occur because the source has no `/` or `%`; this is confirmed
  by grep, and by a link in Phase 3).

### 3.2 Incompatibilities found

| # | Construct in the core | GCC 3.0 result **[measured]** | Port |
|---|---|---|---|
| 1 | `#include <cstdint>` / `<stdint.h>` | `No such file or directory` | New `z80_types.h` with `typedef unsigned char uint8_t; …` (names kept so core bodies are untouched) |
| 2 | `__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__` in the register-pair union | Both macros undefined → `0 == 0` → **big-endian layout silently selected** | Remove the `#if`; define `Z80_LITTLE_ENDIAN` in `z80_types.h`; add a runtime constructor self-check (`RegisterPair p; p.word=0x1234; assert lo==0x34`) in the test suite and a one-shot check in the AY VM init |
| 3 | `= default` on constructor/destructor (`Z80operations`, `Z80::~Z80`) | `parse error before '='` | Empty bodies `{}` |
| 4 | `auto` type deduction (`auto res = static_cast<int16_t>…`, `auto offset = static_cast<int8_t>…`, 6 sites) | error (`ISO C++ forbids …`) | Explicit `int16_t` / `int8_t` |
| 5 | Scoped enumerator access `IntMode::IM1` (C++11 style; enum is unscoped) | error (`'Z::IntMode' is not an …`) | Use bare `IM1`/`IM2` inside the class; `Z80::IM1` outside |
| 6 | Non-static data member initialisers (`bool halted = false;`, `uint8_t prefixOpcode = {0x00};`, `IntMode modeINT = IntMode::IM0;`, `uint8_t sz53n_addTable[256] = {};` …) | `ISO C++ forbids initialization of member`, "making 'x' static" — **error**, and would also make the 1 KB tables static (illegal in a DLL) | Remove the initialisers; initialise in the constructor (the tables are fully overwritten there; zero the others explicitly) |
| 7 | UTF-8 (Spanish) comments | Compiles fine | Keep (or translate to ASCII at the owner's discretion); no action |
| 8 | `const static uint8_t X = …;` in-class constants | Compiles | Keep; **ODR risk**: never bind to a reference/`const&` — checked at link time in Phase 3 (a stray `memcpy`-like template or `Max()` taking a reference would need an out-of-class definition) |
| 9 | `inline` private members defined in `.cpp` | Compiles | Keep (single TU) |
| 10 | `explicit`, pure/virtual dtor, references to members | Compile | Keep |
| 11 | Non-core C++11 (not present in the core but plausible in new code): `override`, `final`, `nullptr`, `enum class`, `static_assert`, in-class `{}` init, `<cstdint>`, `std::` anything | All rejected **[measured]** (`override`/`enum class`: parse error; `nullptr` undeclared; `static_assert`: ISO C++ forbids) | **Coding rule for all new files**: C++98 subset only; compile-time asserts via `typedef char assert_x[(cond)?1:-1];` |
| 12 | `WITH_BREAKPOINT_SUPPORT` blocks | Not compiled (macro undefined) | Keep disabled; `breakpoint()` stays out of the interface |
| 13 | EPOC DLL restrictions (writable statics, global constructors, exceptions, RTTI/STL) | n/a — design rule | Core has none; VM/tests must not use them (`new` with `-fcheck-new` is fine but allocation happens only before playback) |

Verified-OK constructs (compile cleanly) include: `unsigned long long`, 8/16/32-bit `typedef`s, anonymous-struct
unions with named members (the `RegisterPair` layout), references to bytes in `inline` helper arguments, templates
of the `fillArray` kind, virtual pure bus interface with `-fvtable-thunks`, `new` with `-fcheck-new`, plain
integer `/` and `%` (these *compile*, but pull in libgcc helpers at link; avoid on the Z80 path). Code generation
for the 5,500-line `decodeOpcode` family at `-O2`: **[measured]** ~2.3 s compile, no `-Wall` diagnostics, 80,550 B object.

### 3.3 Port policy (keeps upstream mergeable)

* `third_party/z80cpp/` (or `lib/z80/`, see 4.1) holds: pristine upstream copies under `upstream/` (read-only,
  with the original headers), `UPSTREAM.md` (repo URLs, commit ids `bff37d3…` / `2b276f0…`, retrieval date,
  author chain, licence statement), `COPYING` (GPL-3.0 text), and the **ported** `z80.cpp/z80.h/z80operations.h/z80_types.h`.
* The port is **generated** from `upstream/` by a small script (`tools/port-z80cpp.py`, Python 3, runs on the
  developer host only) that performs exactly the transformations in 3.2 (#1–#6) and fails loudly if any pattern no
  longer matches. Rationale: reviewable, repeatable, and re-runnable when upstream fixes land. A `PORTING.md`
  lists every transformation. (The throw-away port used for the measurements above was produced exactly this way
  with ~15 string replacements.)
* No algorithmic change is made in the port. The functional equivalence gate is Phase 2: ZEXDOC/ZEXALL and the
  trace tests must give identical results for the **ported** file built with a modern host compiler (C++98 mode)
  and for the pristine upstream.

---------------------------------------------------------------------------------------------------------------

## 4. Minimal portable CPU library and bus interface

### 4.1 Layout

```
third_party/z80cpp/        (GPL-3.0 boundary; no PatiSonic or Spectrum includes)
  COPYING  UPSTREAM.md  PORTING.md
  upstream/{z80.cpp,z80.h,z80operations.h}      pristine
  z80_types.h  z80operations.h  z80.h  z80.cpp  ported, C++98, GCC 3.0
src/ay_*.{h,cpp}           (PatiSonic-specific; MIT; depends on third_party/z80cpp only through z80operations.h)
tests/z80/ ...             host-only harnesses (never packaged)
```

Because `build-remote.sh` compiles flat files from `src/`, the library is **staged** into `src/` at build time
(the `.psioncfg` already supports `stage` globs; `build-remote.sh` gets one extra `cp third_party/z80cpp/*.{h,cpp} src/`
line, plus unit names `z80` and the AY units in both lists). Unit-name collisions: nothing named `z80` exists
today. The library itself is never edited inside `src/`.

### 4.2 What the library contains / excludes

Included: `Z80` class (registers, flags, MEMPTR, Q, IFF1/2, IM, HALT, NMI line, `reset`, `execute`, all
getters/setters — these are what makes snapshot loading for the future Spectrum emulator possible), `RegisterPair`,
and `Z80operations`. Excluded: breakpoints, exec-done notifications for ZX81 (keep the empty virtual `execDone()`
because ZXMetalCircle's tree uses it; it costs one vtable slot), anything about ULA, contention tables, tape, paging,
screen, sound. `Z80`'s only dependency is the abstract `Z80operations` (verified: the core `#include`s nothing else).

### 4.3 Bus interface (unchanged from upstream so future upstream fixes merge cleanly)

```cpp
class Z80operations {
public:
    Z80operations() {}  virtual ~Z80operations() {}
    virtual uint8_t  fetchOpcode(uint16_t addr) = 0;      // M1 cycle
    virtual uint8_t  peek8(uint16_t addr) = 0;            // memory read cycle
    virtual void     poke8(uint16_t addr, uint8_t v) = 0; // memory write cycle
    virtual uint16_t peek16(uint16_t addr) = 0;           // lo then hi (two peek8-equivalents)
    virtual void     poke16(uint16_t addr, RegisterPair w) = 0; // lo then hi
    virtual uint8_t  inPort(uint16_t port) = 0;
    virtual void     outPort(uint16_t port, uint8_t v) = 0;
    virtual void     addressOnBus(uint16_t addr, int32_t tstates) = 0; // internal/contention-capable idle cycles
    virtual void     interruptHandlingTime(int32_t tstates) = 0;
    virtual bool     isActiveINT() = 0;
    virtual void     execDone() {}
};
```

Open question (Q9): virtual-call overhead on SA-1100 (≈ 3–4 virtual calls per instruction). The plan keeps the
virtual interface for Phases 1–4 and decides on a template/`final`-class devirtualisation only if the Phase 4
benchmark misses its budget (no ARM assembly in any case).

### 4.4 Timing, interrupt and memory-access contract

The CPU holds **no clock**; T-states are accumulated by the bus object. To preserve exact T-state accuracy the
contract below is normative for every bus implementation (AY VM, future Spectrum bus) and is tested in Phase 2.

| Callback | T-states the bus must add | Notes |
|---|---|---|
| `fetchOpcode` | 4 (M1 incl. refresh) | Called once per executed opcode byte, including each prefix byte (DD/FD/ED/CB). While HALTed, every `execute()` call fetches (4 T) again |
| `peek8` / `poke8` | 3 | Each is one memory cycle. `peek16`/`poke16` = two cycles, **low byte first** |
| `inPort` / `outPort` | 4 **base**, plus bus-defined contention | The core passes the full 16-bit port address and holds no I/O timing. Base = 4 T (T1, T2, one automatic wait state, T3), so `IN A,(n)` = 11 T and `OUT (n),A` = 11 T on real hardware; any extra T-states (Spectrum ULA contention on port `#FE`, `#4000-#7FFF` high byte) are added by the bus *inside* the callback, using its own clock at entry. The AY machine bus adds none (exact 4). The upstream example's 3/4 is a simplification of its CP/M shim and is **not** adopted |
| `addressOnBus(addr, n)` | `n` | Internal/idle cycles the core declares (e.g. 5 for LDIR repeat, 2 for `LD SP,HL`…). The address allows a Spectrum bus to apply contention; the AY bus ignores it |

**Contention hooks [verified by inspection of the ported `z80.cpp`]:** every bus cycle goes through exactly the
callbacks above and nothing else touches memory or ports: `fetchOpcode` 6 call sites (+ ED/DD/FD/CB prefix paths),
`peek8` 164, `poke8` 83, `peek16` 47, `poke16` 6 (these two must be implemented by the bus as two byte cycles, low
byte at `addr` then `addr+1`, so contention is applied per byte; the high-byte write order of the inverted-write
instructions is already handled inside the core), `inPort` 11, `outPort` 11, `addressOnBus` 185,
`interruptHandlingTime` 2. There are no hard-coded address-dependent delays in the core. A Spectrum bus therefore
adds `#4000-#7FFF` memory contention and the `#FE` port contention pattern itself, from its clock at callback
entry; the AY bus adds none. Phase 2/7 test: see 8.3 item 5.
| `interruptHandlingTime(n)` | `n` (7) | Added **before** the PC push (2 × `poke8` = +6) and, in IM 2, the vector `peek16` (+6): IM 0/1 acknowledge = 13 T, IM 2 = 19 T, matching hardware |

Execution/interrupt rules (read from `Z80::execute`/`interrupt`):
* `execute()` runs **one instruction** (a prefix byte is a separate call; interrupts are *never* sampled between a
  prefix and its opcode; `EI` delays acceptance by one instruction; `LDIR`-class repeats re-enter as separate
  instructions of 21 T / final 16 T).
* After each instruction, NMI is checked first, then `ffIFF1 && !pendingEI && isActiveINT()` **at the instruction
  boundary**. `isActiveINT()` is a *level*; the bus must make it return true for a window that is at least one
  maximum instruction long (23 T) so no boundary can skip it. The Spectrum window is 32 T (48K) / 36 T (128K); the
  AY VM uses the Spectrum value of 32 T. This is the T-state-accurate behaviour (an interrupt arriving while
  interrupts are disabled is lost, as on hardware; also GME).
* HALT: PC points after the HALT, `halted` makes each `execute()` re-fetch and burn 4 T until an interrupt is
  accepted (which clears `halted`). Fast-forwarding an idle HALT is allowed in the AY VM **only** if the bus advances
  the clock by `k × 4`, increments R by `k` via `setRegR((getRegR()+k)&0x7f | r7)` (public accessors exist), and
  never skips past the INT window start. This needs no core change.
* Memory contract: addresses are `uint16_t` and wrap naturally; the VM must not rely on out-of-range memory
  (GME's mirrored 0x80-byte tail beyond 64 KB is unnecessary when addresses are 16 bits — code wrapping from 0xFFFF
  to 0x0000 reads the stub at 0x0000 exactly as GME's mirror emulates).
* No floating point or division in the core (confirmed by grep: no `/`, `%`, `float`, `double`). The VM's
  clock arithmetic uses Q16 fixed point; the one division-like computation happens in init using the existing
  `divideWide`.
* No allocation: the core allocates nothing; the VM allocates its 64 KB image + event ring once, before `PlayTrack`.

### 4.5 Timestamped I/O events (the shared mechanism)

The bus owns `uint32_t clock` (T-states since reset, wraps harmlessly; differences are what matter). `outPort(port,v)`
records an **I/O event timestamp = clock at entry of `outPort`** (start of the 4 T cycle), written into a fixed-size
ring `{uint32 t; uint16 port; uint8 value}` consumed by the machine layer. Rationale: deterministic, matches how
a Spectrum ULA bus decides contention (cycle start), and is independent of the later sample-quantisation choice.
`inPort` is stamped identically (needed by a future tape/EAR model, unused by AY).

---------------------------------------------------------------------------------------------------------------

## 5. AY virtual machine (ZXAYEMUL, 64 KB, timestamped I/O)

References: ZXAYEMUL format description (header `ZXAYEMUL`, big-endian, self-relative signed 16-bit pointers) and
Game Music Emu's `Ay_Emu.cpp` for run-time behaviour (**read-only reference, LGPL-2.1, no code copied**).

### 5.1 File parsing (`ay_file.{h,cpp}`, no allocation, bounds-checked)

Header (0x14 bytes): `"ZXAYEMUL"`, `fileVersion`, `playerVersion`, 2 unused, `author` ptr, `misc` ptr,
`numSongs-1`, `firstSong`, `songs` ptr. All offsets are **signed 16-bit, big-endian, relative to the position of the
field itself**; reject zero offsets and anything that resolves outside the buffer. Per-song entry (4 bytes): name
ptr, data ptr. Song data: `channelMap[4]` (A,B,C,noise), `length` (frames @ 50 Hz, be16; 0 = unknown), `fade`
(be16), `HiReg`, `LoReg`, `pointsPtr`, `blocksPtr`. Points: `SP`, `INIT`, `INTERRUPT(PLAY)` (be16 each). Blocks:
repeated `{addr be16, len be16, dataPtr be16}` terminated by `addr == 0`. Clamp block `addr+len` to 0x10000 and to
the file end (GME warns and clamps). Reject files > the existing 256 KB limit; AY files are normally < 64 KB.
`fileVersion > 2` → accept with a warning (GME behaviour). Parsing uses only fixed-size locals; metadata (title,
author) can feed the existing UI title path.

### 5.2 Machine start-up (behaviour per ZXAYEMUL spec / GME)

* RAM image `uint8_t ram[65536]` (heap, allocated once). Fill: `0x0000–0x00FF = 0xC9` (RST → RET), `0x0100–0x3FFF = 0xFF`,
  `0x4000–0xFFFF = 0x00`. Copy each block to its address. **All 64 KB is writable** (GME; several tracks write low
  memory) — Q5.
* Registers: `A,B,D,H = HiReg`; `F,C,E,L = LoReg`; shadow set equal; `IX = IY = HiLo`; `SP` from the points table;
  `I = 0`, `R = 0`, IM 0, IFF cleared (`Z80::reset()`).
* `INIT = 0 ⇒ first block address`. Stub at 0x0000: with `PLAY != 0`:
  `DI; CALL init; loop: IM 1; EI; HALT; CALL play; JR loop`; with `PLAY == 0` (player is interrupt-driven by
  the tune itself): `DI; CALL init; loop: IM 2; EI; HALT; JR loop`. `ram[0x38] = 0xFB` (`EI`, followed by the
  filled `RET`). Tunes with their own interrupt routines set `I`/IM 2 themselves.
* Clocks: **Spectrum mode** CPU 3,546,900 Hz, frame = CPU/50 = 70,938 T (GME's constants; real 128K is 70,908 — Q7),
  AY clock = CPU/2 = 1,773,450 Hz — PatiSonic's existing default is 1,773,400 Hz: use the latter to keep
  `Ay38912` unchanged (the 0.003 % difference is inaudible; recorded as a deliberate deviation). **CPC mode**
  (auto-detected, see 5.3): CPU 2,000,000 Hz per GME, AY clock 1,000,000 Hz (Q6).

### 5.3 I/O decoding (OUT/IN)

* Spectrum: `(port & 0xFEFF) == 0xFEFD` → AY register select (`value & 0x0F`); `== 0xBEFD` → AY data write. First
  access latches **spectrum mode**.
* CPC (only while not yet in spectrum mode): high byte `0xF4` → latch data; `0xF6` with `value & 0xC0 == 0xC0` →
  register select from latch (& 0x0F); `== 0x80` → write latch to selected register. First access latches CPC mode
  and switches the clock rates.
* `(port & 0xFF) == 0xFE` writes (beeper, bit 4): ignored in Phase 1 (Q4: whether to model the beeper — GME exposes
  it as a 4th voice and some tunes use it). Everything else: ignored.
* `IN`: `(port & 0xFF) == 0xFE` → `0xFF` (GME: "other values break some beeper tunes"); everything else `0xFF`. Reading
  AY registers via 0xFFFD is not modelled (Q6b).

### 5.4 Interrupts, play loop and AY event ingestion

* A frame counter in T-states raises `isActiveINT()` for the first 32 T of each 70,938-T frame. Played-frame count
  (for `iElapsedSeconds`, song length and end detection) = interrupts delivered.
* The VM is **time-sliced by output sample**: `bool AyPlayer::next(Sample&)` advances the CPU until
  `clock >= sliceEnd`, where `sliceEnd += tstatesPerSample` in **Q16.16 fixed point**
  (`tstatesPerSample = cpuHz·65536 / outRate`, computed once at init with the existing integer `divideWide`;
  ≈ 221.68 T at 16 kHz, ≈ 443.4 T at 8 kHz). Ends of instructions overshoot by ≤ 23 T; the carry-over keeps the long-term rate exact.
* AY register writes seen during the slice go into the event ring with their T-state stamp, then are applied to a
  14-byte register image **at the slice boundary** and handed to `Ay38912::writeRegisters(image, restart13)` once per
  slice that contains writes. Writes to R13 set `restart13` for that call (YM-style "every R13 write restarts the
  envelope", which equals AY hardware; `VtxPlayer`'s `0xFF` sentinel convention is reused internally). Register
  masks applied by the VM before storing: R1/3/5 `& 0x0F`, R6 `& 0x1F`, R8–10 `& 0x1F`, R13 `& 0x0F`; R14/R15 (I/O
  ports) are ignored; `Ay38912` only needs R0–R13.
* This quantises every register write to the output-sample grid (62.5 µs at 16 kHz), one *quarter* of which is the
  AY renderer's own oversampling step. Rationale: **zero change to the synthesis algorithm**, which is a stated
  constraint. If trace comparison (section 8.4) shows audible divergence on "digidrum"/SID-voice tunes (volume
  register written faster than the output rate), the escalation is an **additive** `Ay38912::writeRegister(reg,val)`
  applied at oversample-tick granularity, introduced only with demonstrated necessity (Q10). Not part of Phase 1.
* Cost control without losing accuracy: when `halted` and no INT is pending, the VM jumps the clock to the next INT
  window start (R fix-up as in 4.4), never past the slice end; output-wise this is identical to executing the
  HALT loop. The first INIT call can legitimately run for many frames — the time slicing makes this safe (audio
  continues; PatiSonic outputs the silent AY meanwhile, as GME does).
* Termination: stop after `length` frames if non-zero (plus fade handling TBD, Q3b); if `length == 0`, run until the
  existing 20-minute cap used by MOD/SQT (`20 * 60 * 10` chunks).
* Real-time safety: the render path performs no allocation, no division, no floating point, no logging.

### 5.5 Integration into PatiSonic

* `track_format.h`: add `EAy` **before** `EUnsupported` and a `".ay"` check (3-char suffix, as `.ym`);
  `playback.cpp`: add `PlayAy` and extend `players[]` in the same order; heap `maximum` in `app.cpp` gains
  `+ 65536 + ~4 KB` for `EAy` (it currently adds `inputLimit + decodeLimit`).
* `ReadSample<AyPlayer>` adapter and `iChannelLevel[]` come for free through the existing template/`Ay38912::channelLevel`.
* UI strings: status text, format label table, README, About text, a SIS pkg note; `Q3` decides how multiple songs per
  `.ay` are exposed.
* `AudioOutput`/`Ay38912` remain untouched.

---------------------------------------------------------------------------------------------------------------

## 6. Architecture diagram

```mermaid
flowchart LR
  F[".ay file"] --> P["ay_file: parse + validate"]
  P --> M["AyMachine: 64 KB RAM + stub"]
  M <--> Z["Z80 core (third_party/z80cpp)\nZ80operations bus"]
  Z -- "OUT 0xFFFD/0xBFFD + T-stamp" --> E["event ring"]
  E --> R["register image (14 B)"]
  R --> A["Ay38912 (unchanged)"]
  A --> O["AudioOutput (FIR, gain, A-law)"]
  O --> D["RDevSound 50 ms chunks"]
```

---------------------------------------------------------------------------------------------------------------

## 7. Constraints → how each is enforced

| Constraint | Enforcement |
|---|---|
| No from-scratch Z80 | Baseline = vendored z80cpp; port is mechanical and scripted |
| Don't touch AY algorithm | Only existing `writeRegisters`/`renderSample` are used; Q10 is the only (additive, gated) exception |
| No float in Z80 path | grep gate in Phase 1 (`float|double` forbidden in core, bus, VM; compile with `-msoft-float` and check object for `__*sf*`/`__*df*` libgcc symbols at link) |
| No allocation while rendering | All buffers allocated in `AyPlayer` construction/`open()`; Phase 3 acceptance checks min-free-heap log is constant |
| T-state accuracy incl. interrupts | Section 4.4 contract + Phase 2 timing/trace tests |
| No ULA/tape/graphics/paging in CPU lib | Directory/licence boundary; library includes only `z80_types.h`; CI-by-script grep for forbidden names |
| No premature ARM assembly | Only measured need (Phase 4 budget miss) can reopen; C++ options (inline bus/template) come first |
| Implement nothing before review | This document only |

---------------------------------------------------------------------------------------------------------------

## 8. Validation plan

### 8.1 Host harness layout (not packaged, not in `src/`)

`tests/z80/` builds with the host g++ in **`-std=gnu++98 -pedantic -Wall -Wextra`** (so any C++11 creep fails)
against the *ported* sources, plus a second build against pristine upstream for differential runs.

### 8.2 ZEXDOC / ZEXALL (correctness)

* CP/M shim as in upstream's `example/z80sim.cpp` (BDOS 2 and 9 only; trap at 0x0005; load at 0x0100).
* Pass criteria: every line `OK`, no `ERROR`, and the CRC lines identical between pristine upstream and ported builds.
  ZEXALL baseline **[measured]**: 46.73 G T-states, 72.5 s on the host.
* Gate: run both; archive logs under `docs/` only if small (otherwise CI artefact).
* On EPOC32 hardware ZEXALL = 46.7 G T-states, which at an **[estimate]** 15–30 MT/s is ≈ 26–52 minutes; run it once
  at Phase 4, with per-test lines appended to a log file so an interrupted run still yields partial coverage
  (CRCs cannot be truncated). If throughput is lower, ZEXDOC alone (also ≈ half-hour class) is the on-device gate and ZEXALL stays host-only.

### 8.3 Instruction timing and bus-order tests

1. **Reference T-state table test**: for every opcode in the unprefixed, CB, ED, DD/FD, DDCB/FDCB maps, execute from
   a fixed machine state through the contract bus (4.4) and compare the T-state counter and the ordered
   `{M1,MR,MW,IO,idle}` event list against an independent reference. Reference candidates (decide at Phase 2):
   * **SingleStepTests/z80** (`v1/*.json`, MIT licence **[measured]**; per-cycle traces, registers incl. WZ/Q, ports);
     data-only, used by the host harness, not shipped. Availability/format to be re-verified when adopting.
   * Fuse's `z80` test vectors (`tests.in/.expected`, GPL-2+; data only, dev-time only).
   * Zilog UM0080 timing tables transcribed into a table in the test, as a human cross-check for the above.
2. **Interrupt tests**: IM 0/1/2 acknowledge = 13/13/19 T; `EI` one-instruction delay; INT lost while DI; INT during
   HALT leaves PC after the HALT; NMI path (11 T); `LD A,I`/`LD A,R` flag P/V sampling of IFF2; INT window shorter than the longest
   instruction must not be missed (32 T vs 23 T); `LDIR` interrupted mid-block returns to the instruction start.
3. **Flag/undocumented**: Patrik Rak's `z80test` (Q/MEMPTR flags) and `z80ccf`-class tests, as upstream claims
   support for them. Licence/redistribution of the test binaries to be checked before copying; these are dev-time only.
4. **GCC 3.0 gate**: after each core/VM change, `psion build` compile + link of a trimmed config must remain
   warning-free with `-Wall`; **endianness assertion test** (4.2 #2) run on the host *and* once on device as part of the benchmark executable.

5. **Contention-hook mini-bus test** (Phase 2 on the host; re-run as the Phase 7 gate with the 48K-timing bus). A test
   bus implements Spectrum 48K contention: memory accesses (`fetchOpcode`, `peek8`/`poke8`, and `addressOnBus`
   cycles) to `#4000-#7FFF`, and port accesses with low bit 0 (`#FE`) or high byte in `#40-#7F`, are delayed by the
   documented ULA pattern from the bus clock at callback entry; every other address/port is uncontended. Checks:
   (a) the same instruction streams run from `#8000` take exactly the contract T-states and from `#4000` take the
   contended count (e.g. `LD A,(HL)`, `PUSH`, `LDIR`, `INC (HL)`, `IN A,(#FE)`, `OUT (#FE),A`, `IN r,(C)` with
   B in `#40-#7F`); (b) the recorded callback sequence (kind, address, clock-at-entry) is identical between the
   contended and uncontended bus for the same stream, i.e. the core never changes behaviour with timing; (c) the AY
   VM bus on the same streams is uncontended everywhere (base 4 T I/O, 3 T memory, 4 T M1). `peek16`/`poke16` are
   implemented by the test bus as two byte cycles to prove per-byte contention is possible.

### 8.4 Reference AY playback traces

* Build a **trace tool** (host) that, for a corpus of `.ay` files (chosen for features: Spectrum 128, CPC, IM 2
  self-interrupting, beeper-only, digidrum/SID-voice, tunes with low-memory data, a deliberately corrupt file), runs
  the VM headlessly for N frames and dumps `(frame, T-offset, reg, value)` AY write events plus the frame-level
  register image.
* Compare against a reference trace produced by GME's `Ay_Emu` (built on the host only, as a **test oracle; not
  linked into PatiSonic**) with a patched `Ay_Apu::write` logging callback, or against `ayemul`/`zxtune` register
  dumps where available. Acceptance: identical register-image sequence per frame for all non-timing-sensitive tunes;
  for tunes where event T-offsets differ, a per-event deviation report with a tolerance of ±1 sample-slice
  (≈ 222 T at 16 kHz) and an explanation list (known GME differences: IM-2 acknowledge 18 vs 19 T, fixed 12 T INT
  vs per-instruction boundary; GME has no WZ/Q; frame length constant).
* Audio-level check: render N seconds to 16-bit PCM from the VM through `Ay38912` and from the existing player on
  an equivalent register dump (round-trip a YM/VTX through the same `Ay38912`) and compare sample-exactly — guarantees the AY side is
  unchanged.
* Failure-mode corpus: truncated header, offsets out of range, zero block length, `addr+len > 0x10000`, missing
  songs, `INIT`/`PLAY` pointing into data, infinite INIT, stack overflow into code: must produce a clean error or
  continuous (silent) audio, never a crash or heap growth.

---------------------------------------------------------------------------------------------------------------

## 9. Benchmark procedure (Linux and EPOC32 hardware)

Metrics (all integer-only reporting): **MT/s** (millions of T-states emulated per second), **render ratio**
(CPU time to render 1 s of AY audio ÷ 1 s), **worst chunk render time**, **minimum free heap**, binary size.

### 9.1 Linux (host)

1. Build `tests/z80bench` (host, `-O2 -std=gnu++98`) with the *same sources* as the EPOC build.
2. Workloads: (a) ZEXALL (throughput, 46.7 G T); (b) synthetic NOP/LD/ALU/LDIR mixes of 100 M T-states
   (isolates the bus overhead); (c) the AY corpus rendered for 60 s of audio via `AyPlayer::next()` including `Ay38912`.
3. Record: min/median of 5 runs, `perf`/`time` output, host CPU model, compiler flags. Purpose: regression baseline,
   *not* a target for the device.
4. Optional ARM-emulated check: not required; QEMU timings must not be used as device estimates.

### 9.2 EPOC32 (netBook, StrongARM)

Use the existing toolchain only; **no device access happens in this planning task**, and the device flow below is
for later phases and needs the owner's approval for deploys.

1. Create a **console EXE** `AyBench` (modelled on `psion-toolchain/examples/hello-console`: UIDs, `-D__EXE__`,
   `eexe.lib`) so it does not share the PatiSonic app UID/footprint. Output is a log file `C:\ayz80.log`
   (same pattern as `C:\netbook-player.log`); results are also checked into a table in this document/PR.
2. Build: `psion doctor` → `psion build --config <bench .psioncfg> --project-dir .` (the `.psioncfg` for the bench
   is project-local; the toolchain repo is not modified). Package as a SIS with `makesis` via a `steps` entry.
3. Transfer and run: `psion device status` → `psion device deploy <sis> --approve` (backup/rename/digest rollback built in) →
   the user starts the app from the netBook launcher (`psion device run` is documented as *unverified*); retrieve with `psion device get`.
   Keep the netBook on external power, screen saver off, no other apps; record battery/AC, free RAM, clock mode if the OS reports it.
4. Test sequence (each logged with `User::TickCount()` deltas **and** `TTime`-based wall time, since TickCount
   granularity is coarse — measure ≥ 10 s windows):
   a. Endianness/ABI self-test: `sizeof(RegisterPair)==2`, byte order, `sizeof(Z80)`.
   b. Micro-benchmarks: 20 M T-states each of NOP stream, ALU mix, `LDIR`, `HALT` loop; report MT/s.
   c. ZEXDOC (full) with per-test log lines (≈ 30–50 min [estimate]); ZEXALL if time allows.
   d. AY render: 60 s of each corpus tune through the real `AyPlayer` + `Ay38912` + `AudioOutput` **without** `RDevSound`:
      render ratio and worst 50 ms-chunk time.
   e. End-to-end: PatiSonic with `.ay`, 10-minute run, compare `Playback … max render … wait` lines already logged by
      `PlayTrack` (heap free/min every 30 s) — no underruns (`KErrTimedOut`), min-free-heap flat after the first minute.
5. **Budgets [proposed; to be confirmed against the first measurements]**: worst-case render of a 50 ms chunk
   ≤ 50 % of 50 ms (25 ms) for the heaviest corpus tune at 16 kHz filtered mode; average render ratio ≤ 35 %;
   no heap growth; achieved ≥ 8 MT/s on the HALT-free mix (3.55 MT/s is needed for real-time Spectrum speed, leaving UI headroom).
   Rough prior **[estimate]**: 3.55 MT/s ≈ 0.8 M instructions/s; at 206 MHz that leaves ~250 ARM cycles per Z80
   instruction — likely sufficient for AY playback (the AY synth + FIR already run in time on-device) but not
   enough margin for a full Spectrum without optimisation; hence the gate before any devirtualisation work.
6. Reporting: a table in the PR (host vs device, per workload) and the raw logs attached.

---------------------------------------------------------------------------------------------------------------

## 10. Phased implementation plan with independent acceptance criteria

| Phase | Deliverable | Independent acceptance criteria |
|---|---|---|
| **0 — Decisions & provenance** | Answers to Q1–Q3; `third_party/z80cpp/{COPYING,UPSTREAM.md}` plan agreed; licence notice text drafted; see 'Phase 0 licensing work items' below | Q1 recorded as option A (done); Q1b review complete; notice, LICENSE/README and source-availability wording agreed; owner sign-off on baseline commit ids; no code |
| **1 — Port & GCC 3.0 gate** | Pristine `upstream/`, `tools/port-z80cpp.py`, ported `z80*.{h,cpp}`, `PORTING.md`; trimmed `.psioncfg` (project-local) that compiles/links the core alone | `psion build` compile **and link** of core with PatiSonic flags + `-Wall`: 0 errors/0 warnings; no libgcc division/float symbols (`nm -u`); no writable statics (`objdump -h` `.data`/`.bss` empty for core); endian self-check present; regenerating the port is byte-identical to the committed files |
| **2 — Host verification** | `tests/z80/`: CP/M shim, ZEXDOC/ZEXALL, timing & interrupt tests, differential vs pristine upstream | ZEXDOC+ZEXALL all `OK` on ported build and CRCs identical to pristine; 100 % of unprefixed/CB/ED/DD/FD/DDCB opcodes pass the T-state + bus-order comparison; interrupt test list (8.3.2) passes; builds clean with `-std=gnu++98 -pedantic` |
| **3 — AY machine & trace tooling (host)** | `ay_file`, `ay_machine`, trace tool, corpus | Parser rejects every malformed corpus file without out-of-range access (ASAN/UBSAN clean); register-image sequence matches GME oracle on the agreed corpus; deviations listed and explained; zero allocations after init (instrumented allocator test) |
| **4 — AY player + EPOC32 compile** | `AyPlayer::next(Sample&)`, Q16 slicing, HALT fast-forward; EPOC unit added to build scripts (and the `.psioncfg` handed to its owner) | Host audio output through the real `Ay38912` is stable (golden-PCM hash) and equals the pre-existing pipeline on a round-tripped register dump; `psion build` of full PatiSonic succeeds with no new warnings; SIS size delta reported |
| **5 — PatiSonic integration** | `EAy`, `PlayAy`, heap limit, UI strings, README/notices, recognizer/browser behaviour, multi-song UX per Q3 | `.ay` is browsable/recognised/queued like other formats; non-AY formats show unchanged behaviour (compare their sample output hashes before/after); stop/pause/seek-less operations behave; no regression in existing playlist/shuffle tests (manual list) |
| **6 — Hardware benchmark & acceptance** | `AyBench` EXE, logs, results table | Section 9.2 steps a–e completed; budgets met or an agreed remediation list; ZEXDOC passes on device (or a documented, owner-approved substitute); 10-minute playback without underrun/heap growth for the corpus |
| **7 — Core hand-off for full Spectrum (separate project)** | `third_party/z80cpp` consumable standalone; interface doc; contention hook (`addressOnBus`) validated by a mini-bus test | Library builds with a different bus (a 48K-timing test bus) without edits; ULA/paging/tape absent from the library (grep gate); Q9 devirtualisation decision recorded from measurements |

Each phase merges on its own, with a green `psion build` of the existing app, and with the previous
phase's acceptance rerun.

### 10.0 Q1b audit: bundled and derived pieces (GPL-3.0 binary)

Owner stance (relayed, confirmed "yes"): QL32 stays MIT; its code in PatiSonic may be distributed inside a GPL-3.0
combined binary. MIT is GPL-3.0-compatible (one-way: MIT code may be included in a GPL-3.0 work). Evidence below was
read from this repo and the local `QL32-mod` checkout (branch `codex/mod-playback`); `gh repo view zxosg/ql32`
reports **no licence** and the checkout has **no `LICENSE`/`COPYING`**.

| Piece | Origin / holder | Licence evidence | GPL-3.0 binary? |
|---|---|---|---|
| `src/ay38912.cpp` | Adapted from QL32-mod `src/music/ay38912.cpp` (zxosg/Omega, git authors `omega`/`zxosg`); header says zxtune used as behaviour reference only | QL32 `main` now has an MIT `LICENSE` (see Q1b-1) | OK (Q1b-1 resolved for QL32-owned code) |
| `src/pt3.cpp`, `pt3_tables.cpp`, `sqt.cpp`, `mod.cpp` | Same: adapted from QL32-mod; QL32 notices say independent implementations, Bulba tables/behaviour as reference, OpenMPT comparison only, "no player source copied" | As above | OK; tables are factual data (period tables). `mod.cpp` differs between `main` and the branch we derived from (branch only) |
| `src/vtx_engine.*`, `ym.cpp` | PatiSonic-original/trimmed from QL32 YM/VTX loaders ("bounded subset of the QL32 YM loader"); ST-Sound (MIT, A. Carré) is a QL32 reference only, no code | As above | OK |
| `src/lh5.cpp` | Adapted from QL32-mod `lh5.cpp`. **No header or provenance**; structure (Huffman tables, constants Nc/Nt/Np/Threshold) mirrors the classic LHA/ar002 algorithm; QL32 notices do not mention Okumura/LHa | Unclear: QL32 notices never mention LHA/Okumura; original source/licence unconfirmed | **Open (Q1b-2)**; analysis and options in 10.0.2 |
| `src/stc.cpp` | PatiSonic; ZXTune `soundtracker_compiled.cpp` as format reference (README) | zxtune LGPL-3.0; user: no copied source found, header credits ZXTune's format description/renderer as references | OK; **Q1b-3 resolved as reference-only**; keep attribution and wording "reference only" (LGPL-3.0 is GPL-3-compatible anyway) |
| `src/playback.cpp`, `app.cpp`, `audio_output.*`, `recognizer.cpp`, `track_format.h`, `shuffle.h`, `pt3.h`, `sqt.h`, `mod.h`, `stc.h`, `playback.h` | PatiSonic (Omega / Patisoners) | MIT (`LICENSE`) | OK |
| `app.cpp:1887` About string "Eikon, RDevSound and QL32 music engines \| MIT license" | PatiSonic | — | **Must be reworded** (Phase 0 item 5) |
| `epoc/netbook.{def,pkg,rss}`, `recognizer.def` | PatiSonic; resource syntax per SDK | MIT | OK |
| `tools/build*.sh`, `make-aif.py`, `make-icons.py` | PatiSonic scripts (FFmpeg, psion CLI are external, not shipped) | MIT | OK |
| `assets/icons/*.png/*.bmp` | PatiSonic artwork; git author `zxosg`; generation by FFmpeg | Made by the project owner (user statement) | **Resolved (Q1b-4)**: original artwork; covered by the PatiSonic licence |
| Psion/Symbian ER5 SDK headers, import libs, runtime (Eikon, RDevSound, libgcc/ER5 libs linked into `.app`) | Symbian/Psion proprietary, not in repo | Proprietary SDK terms | **Low residual risk (Q1b-5)**: measured glue only (~8 KB), SDK licence silent on distributing products; owner sign-off, see 10.0.3 (not legal advice) |
| New: `third_party/z80cpp` | J. L. Sánchez / deesix / ZXMetalCircle | GPL-3.0-only (see 2.3) | OK, defines the combined licence |
| GME, ZXAYEMUL spec, SingleStepTests (MIT), Fuse (GPL-2+), z80test, ZEXDOC/ZEXALL | Reference/test only, not shipped | — | Not part of the binary; keep out of `src/` and the SIS |
| Music files | none in repo | QL32 notice: no redistributable samples | Do not bundle test `.ay` files unless licensed |

**Result:** no piece with an incompatible licence has been found (no non-commercial, advertising-clause, GPL-2-only or
copied-code-with-incompatible-licence in the binary). Status of Q1b items:

| Item | Status |
|---|---|
| Q1b-1 QL32 licence | **Resolved for QL32-owned code** (10.0.1) |
| Q1b-2 `lh5.cpp` provenance | **Resolved** by owner attestation ("checked, ok", 2026-12-09; text in `THIRD_PARTY_NOTICES.md`); the differential test (10.1 item 9) stays planned as independent evidence |
| Q1b-3 `stc.cpp` | **Resolved**: reference only, keep attribution |
| Q1b-4 icon artwork | **Resolved**: made by the owner |
| Q1b-5 ER5 SDK objects/libs vs GPL | **Reduced to low residual risk** [measured]: `edll.o` 152 B + import thunks only; Symbian licence read (10.0.3); owner sign-off and notices pending |

The QL32 `THIRD_PARTY_NOTICES.md` is still only on branch `codex/mod-playback` and must be copied into this repo.

#### 10.0.1 Q1b-1: QL32 licence (verified 2026-12-09 with `gh`, read-only)

* `zxosg/ql32` `main` contains `LICENSE` (blob `10c0a4c8…`, "MIT License", "Copyright (c) 2026 QL/32 contributors"),
  added by commit `134c20f` ("Add MIT license", author `omega`, 2026-12-09T19:05Z). GitHub now reports MIT.
* **Caveat:** the files PatiSonic was adapted from live on branch `codex/mod-playback`, which has diverged from
  `main` (2 ahead, 80 behind) and does **not** contain `LICENSE`. For `ay38912`, `lh5`, `pt3`, `pt3_tables`, `sqt`
  the blobs on `main` are byte-identical to the branch; `mod.cpp` differs (branch-only version). Recommendation:
  also commit/cherry-pick the `LICENSE` onto `codex/mod-playback` (or merge it) so that the exact derived revision
  carries the licence, and record the QL32 commit ids PatiSonic adapted from in `THIRD_PARTY_NOTICES.md`.
* Contributors: `gh api contributors` lists `zxosg` (354) and `jan-pal` (169). Local git authors: `omega`/`zxosg`
  (same e-mail) and `jan-pal`. Commits touching `src/music` are only by `omega` and `zxosg` (20 commits, none by
  `jan-pal`). `omega`, `zxosg` and the session user `jan-pal` appear to be the same person/owner, but this is an
  inference from account names and e-mail addresses: **owner to confirm that all three identities are theirs, or
  obtain explicit permission from any other contributor.** The LICENSE's "QL/32 contributors" holder line is
  generic; consider naming the holder consistently with PatiSonic ("Omega / Patisoners").
* Scope: the MIT grant covers QL32-owned code only. Code in QL32 that was itself adapted from third parties still
  needs its own provenance (Q1b-2). The ST-Sound "MIT" mention in QL32 notices is a behavioural reference and grants
  nothing for QL32 code.

#### 10.0.2 Q1b-2: `lh5.cpp` provenance

Evidence gathered (QL32-mod checkout, `git log`, code inspection):
* Added in a single commit `add03ee` (zxosg, 2026-11-17, "Add session-owned resources and suspendable UI commands",
  248 lines + header); later edited by `f5ec1b2`/`73b9c48` (omega; chunked dictionary, bounds) and `f413838`. No earlier
  history exists, so it is not provable whether it was written there or adapted from older code. The file has no
  header, author or licence comment; QL32 notices and docs never name LHA/Okumura/ar002; `docs/plans` mention only
  `libayemu` (GPL-2.0) as an unused candidate.
* Code: it implements the LH5 format (8 KiB window, Nc/Nt/Np constants, pt/c/p Huffman trees, special zero run).
  Its structure differs from the classic Okumura `ar002`/LHa decoder: canonical Huffman decode with
  `count/first/index` arrays and `std::vector`/`std::array` containers instead of the table-driven `make_table`,
  `fillbuf`/`getbits` globals. This is some evidence it is not a literal copy. However, the comment "LHA inserts the
  special zero run after the entry at i_special - 1. The reference decoder tests the cursor after incrementing it"
  shows it was written with a reference decoder in view (`i_special` is the LHa `read_pt_len` variable name), so
  derivation of logic cannot be excluded. The file format itself is not copyrightable; only expression is.
* **Owner-verified note (QL32, 2026-12-09):** "Adapted from QL32-mod's LH5 decoder, introduced for VTX playback and
  later reused for compressed YM. QL32 documents evaluating libayemu without copying its code. Earlier
  implementation provenance remains unconfirmed." This agrees with the history above (first appearance `add03ee`,
  VTX plan `docs/plans/ay-vtx-olimex.md` lists libayemu as unused candidate). It establishes that the decoder is
  QL32-authored in the repository and contains no libayemu code, but **not** where the underlying LH5 implementation
  came from.
* **Lineage re-examination of `lh5.cpp` (full read, 248 lines):**
  * No copyright string, author name, URL or licence text anywhere in the file; the header `lh5.hpp` has none either.
  * Naming does **not** follow the Okumura `ar002`/LHa family (`fillbuf`, `getbits`, `bitbuf`, `subbitbuf`,
    `make_table`, `tbl`, `left[]/right[]`, `c_len/pt_len`, `DICSIZ`, `NC/NT/NP`, `MAXMATCH`, `THRESHOLD`): the file uses
    `Bits`, `Huffman`, `readPtLengths`, `readCodeLengths`, `DictionarySize`, `MaxMatch`, `Threshold`, `Nc/Nt/Np`,
    `CBits/TBits/PBits`. Only the symbols `Nc`, `Nt`, `Np`, `MaxMatch` and `Threshold` coincide, and these are the
    format's parameter names (and `Nc = 256 + MaxMatch - Threshold + 1`, `Nt = 19` are format-mandated values).
  * Structure differs: bit-by-bit reader, canonical-code decoding via `count/first/index` arrays (no `make_table`
    lookup tables, no tree arrays `left/right`), C++ containers, a block-chunked 512 B dictionary (a QL32-specific
    memory optimisation), explicit error returns. It does not resemble lhasa (`lha_lh_new_decoder`, tree/bit-stream
    split), libarchive's LHA reader, or ST-Sound's Okumura-derived `LzhLib.cpp`.
  * Two features track the LHA reference decoder's exact quirks: the "special zero run" after entry `i_special - 1`
    (`i_special` is the Okumura `read_pt_len` name, quoted in a comment) and the single-symbol "constant tree" case
    (`n == 0` then read one symbol). They are format facts required for correct output and are documented in public
    descriptions of the format, so they do not by themselves show copying; they do show the author consulted a
    reference decoder or an equivalent description.
  * Verdict: the file reads as an independent re-expression, not a copy of the common LHA decoders, with a reference
    consulted. This is circumstantial evidence only; it cannot be turned into a proof of clean-room authorship.
* **Comparison evidence (user-supplied, consistent with the review above):**

| Candidate source | Evidence | Reading |
|---|---|---|
| libayemu (`lh5dec.c`, GPL-2.0) | `lh5.cpp` arrived in `add03ee` together with QL32's first VTX player; `docs/plans/ay-vtx-olimex.md` names libayemu as a candidate; QL32's later notices say it was evaluated, no code copied or linked. libayemu uses fixed lookup tables and tree traversal; QL32 uses canonical-code ranges and one-bit-at-a-time decoding. Both apply the special zero run after incrementing the index | Different design; the shared zero-run rule is an LH5 format rule, not shared code. No copying shown |
| ST-Sound (`LzhLib.cpp`, Okumura/Medina lineage) | YM support came later (`f413838`) and calls the existing `decodeLh5` for compressed YM, so YM reused the decoder rather than introducing it. `LzhLib.cpp` uses the older table-based Okumura design; no distinctive match with QL32's code in the compared sections | No match found. Commit order does not exclude that ST-Sound was consulted earlier |
| Okumura `ar002`/LHa, lhasa, libarchive | Naming and structure comparison above | No distinctive match |

  **Conclusion:** the evidence supports QL32's decoder being an independent implementation, but does not prove it.
  Remaining uncertainty, stated plainly: the code was written with a reference decoder or equivalent description in
  view, no pre-`add03ee` history exists, and a diff-level comparison is limited to the sections inspected. The
  recommendation stands unchanged: **owner attestation plus differential test (option 1)**; fall back to lhasa
  (option 2) only if authorship cannot be attested or a rights-holder concern appears.
* (a) **Licence risk if it derived from a non-GPL-compatible source.** The classic Okumura `ar002` and the LHa-for-UNIX
  family were released under informal "freely usable/public domain-like" terms whose redistribution status is unclear
  and, depending on the variant, may carry restrictions (for example on commercial use or modification notices). If
  `lh5.cpp` were a derivative of such code, QL32's MIT statement would not cover it and an incompatible or unclear
  upstream term could taint a GPL-3.0 binary (GPL requires all terms to be GPL-compatible, no extra restrictions).
  Likelihood from the evidence above: low. Impact if wrong: a rights holder could object to distribution; remedy would
  be removing or replacing the decoder. Format knowledge, algorithms and parameter values are not copyrightable; only
  expression is. Copying from libayemu (GPL-2.0-only) is excluded by the QL32 note and by the different structure.

Options (decide in Phase 0), with effort estimates:
1. **Accept as QL32-authored (owner is sole author; MIT).** Owner attests in `THIRD_PARTY_NOTICES.md` that the decoder
   is original QL32 code written from the LHA format description and a reference decoder used for behaviour, with
   no code copied. Add a dev-time differential test (output equality against a known-good LH5 implementation on real
   `.vtx` and `.ym` fixtures; the tool is not shipped). Effort: about 0.5 day (notice text plus test harness).
   Residual risk: low, unprovable earlier provenance remains disclosed rather than eliminated.
2. **Replace with a known-licensed decoder** behind the existing `lh5.h` interface. Verified candidates (headers read
   via `gh`): *lhasa* (fragglet, ISC, a purpose-built LHA decompression library with a decoder API; GPL-compatible);
   *libarchive* `archive_read_support_format_lha.c` (BSD-2-Clause, Michihiro Nakajima, independent LHA implementation;
   heavy API/dependency surface, would need extraction of the LH5 decoder core only); *ST-Sound* `LZH/` (BSD-style
   header, repo reported MIT, but the file itself says "Original LZH code by Haruhiko Okumura (1991) and Kerwin F.
   Medina (1996)", which re-imports the very Okumura lineage question, so it is **not recommended**). Not usable:
   libayemu (GPL-2.0-only), LHa-for-UNIX/ar002 (unclear terms). Effort: 2-4 days: extract and port to GCC 3.0
   (no `<stdint.h>`, C++98 only), meet the no-allocation-in-render and small-heap constraints (the chunked 512 B
   dictionary and error handling are replaced, so memory behaviour must be re-validated), re-verify against all
   fixtures, update notices. Risk: new GCC 3.0 and memory-footprint regressions; a gain only in provenance clarity.
3. **Clean-room rewrite** from the written LH5 format description only, by someone who has not copied from any
   decoder, with the existing decoder used only as a black-box test oracle and a short design note in `PORTING.md`.
   Effort: 2-3 days plus review. Honest limitation: the current owner has already seen `lh5.cpp` and reference
   decoders, so a rewrite by the same person is not strictly "clean-room"; the benefit is mostly documentation.
4. **Drop LHA-wrapped input** from the GPL binary: last resort (loses packed `.ym`/`.vtx`).

**Recommendation:** option 1 now, as the owner-verified record plus the structural evidence supports it and the effort
is small; this closes Q1b-2 for Phase 0 as "accepted with documented residual risk". Do option 2 with lhasa
only if the owner cannot state that they (or QL32's author, who is the same person) wrote or independently
re-expressed the code, or if a rights-holder concern surfaces. Option 3 gives little over option 1.
Phase 0 gate: the attestation text in `THIRD_PARTY_NOTICES.md` and the differential test exist before the first
distributed binary containing the Z80 core.

#### 10.0.3 Q1b-5: ER5 SDK objects and GPL-3.0 (not legal advice)

Method **[measured]**: read-only inspection on the remote ER5 SDK (psion toolchain helper library, no device access,
toolchain repo untouched, no SDK file copied into any repo): `arm-epoc-pe-size/nm/objdump` on the SDK objects, and a
rebuild of this tree in a temporary directory with the production flags plus a linker `-Map` (maps not committed). The
rebuilt `PatiSonic.app` is 81,624 B (an earlier scratch build was 81,952 B, from a different source state), so only the
map attribution below is relied on.

What is linked (`tools/build-remote.sh` lines 22-31, the psion `.psioncfg`): `edll.o` plus import libraries `eikon, apparc,
cone, ws32, gdi, fbscli, efsrv, euser` (`.lib`) for `PatiSonic.app`, and `edll.o`, `apparc.lib`, `euser.lib` for the
recogniser, all from `$EPOCROOT/epoc32/release/marm/rel/` (`EPOCROOT=/psion/epoc_cpp_sdk`, files dated 2002-03-26).
The SIS (`netbook.pkg`) ships only PatiSonic's own `.app/.rsc/.aif/.rdl`; **no SDK DLLs are redistributed**.

**[measured] `edll.o`** (1,853 B file): `.text` 0x98 = **152 B**, `.idata$3` 32 B, no `.data`/`.bss`. It defines `_E32Dll`
(a one-instruction stub) and ten `Dll::*` wrappers (`GlobalAlloc`, `GlobalAllocated`, `GlobalRead`, `GlobalWrite`,
`SetTls`, `Tls`, `FreeTls`, `InitialiseData`, `FreeData`, `FileName`), each a 3-4 instruction thunk that loads an ordinal
and branches to an `euser` import (`UserSvr::Dll*`). Undefined: those imports and `E32Dll(TDllReason)` (supplied by the
application). No algorithms, tables or strings.

**[measured] Import libraries contribute only import thunks.** Every archive member's `.text` is at most 12 bytes
(`ldr r12,[pc]; ldr pc,[r12]; .word`), no `.data`/`.bss`:

| Lib | Members | Total `.text` | Max per member |
|---|---|---|---|
| eikon | 2,363 | 28,332 B | 12 B |
| euser | 1,877 | 22,500 B | 12 B |
| ws32 | 317 | 3,780 B | 12 B |
| cone | 191 | 2,268 B | 12 B |
| efsrv | 217 | 2,580 B | 12 B |
| gdi | 173 | 2,052 B | 12 B |
| fbscli | 145 | 1,716 B | 12 B |
| apparc | 105 | 1,236 B | 12 B |

**[measured] What reaches `PatiSonic.app`** (link map, pulled members only): `.text` 0x12c00 (76,800 B) = PatiSonic objects
72,336 B + **322 import-thunk members, 3,864 B** + `edll.o` 152 B; `.idata` 0x1200 = 4,260 B from lib members + 32 B
from `edll.o`; `.edata`/`.reloc` are generated from PatiSonic's own export list. So about 4 KB of `.text` and 4.3 KB of
import tables are SDK-derived: purely mechanical import glue, no SDK algorithmic code, data tables or strings.

**[measured] SDK licence text**: `/psion/epoc_cpp_sdk/licence.txt` (8.5 KB, "Symbian EPOC Release 5 C++ Software
Development Kit"; not reproduced in this repo). `readme.txt` is (c) Symbian 1997-1999; `epoc32/readme.txt` says the
Gnupoc Linux patch is GPL (c) Alfred E. Heggestad (a build-host tool, not linked into binaries). Facts from the licence:
* Grant: "right to use one copy of the SDK ... for designing, developing and testing software products" that run on
  EPOC devices. It does not expressly grant, or forbid, distributing such products.
* "you must not distribute copies of the SDK, or any component of the SDK", except (d) example code in `\epoc32ex\`,
  `\boss\`, `\wpeng\`, `\word\`, `\apparc\tsrc\`, `\apparc\tdata\`, `\eikon\src\` and (e) "REDISTRIBUTABLE COMPONENTS"
  in `\epoc32\release\winc\deb\`, `\epoc32\release\winc\rel\`, `\epoc32\tools\epocinst\`. `edll.o` and the `.lib` files
  live in `\epoc32\release\marm\rel\`, **not a listed redistributable directory**.
* For redistributable/modified components: notice "This product includes software licensed from Symbian Ltd (c) Symbian
  Ltd 1998-9", no use of Symbian trademarks, indemnity, no further end-user distribution of those components.
* No reverse engineering "except ... as expressly permitted by applicable law". The `objdump -d` view used here touched
  `edll.o` and a few lib members only to learn thunk shape and size; only those facts are recorded, and the inspection
  should not be extended without the owner's decision.
* No patent licence; "licensed to you without fee".

Analysis:
1. *Does GPL apply, and which version?* Yes once `third_party/z80cpp` (GPL-3.0-only, no "or later") is linked into
   the same executable: the combined `.app` is a covered work under **GPLv3** (not v2, not "or later"). PatiSonic's own
   files stay MIT as files.
2. *What SDK code ends up in the binary?* **[measured]** only 152 B of `edll.o` and about 322 twelve-byte import thunks
   plus import tables. SDK headers add inline code/constants (not measured separately).
3. *GPLv3 section 1 "System Libraries".* The exception covers non-work components that (a) are included in the normal
   packaging of a Major Component (OS, window system, the compiler used) but are not part of it, and (b) serve only to
   enable use of the work with that component or implement a Standard Interface with public source. The glue plausibly
   fits (a)/(b) as OS/compiler interface stubs, but that reading is untested. Section 6 then lets Corresponding Source
   omit System Libraries. **These provisions grant no right to redistribute proprietary SDK material; they only say
   how GPL's source obligations treat it.**
4. *Is the exposure trivial?* Technically yes: no algorithms or data, about 8 KB of ABI-forced glue, no SDK file in the
   SIS. Legally the Symbian licence neither expressly allows nor forbids distributing a product embedding this glue; the
   redistribution ban is aimed at copies of the SDK and its components, while the SDK's whole purpose is to build device
   software, which supports the view that linking is intended. That is a reading, not stated text: **residual risk low
   but not zero**. GPL enforcement belongs to GPL copyright holders; SDK terms are a separate matter.
5. *Own `_E32Dll`/`edll.o` replacement?* Not worth it for licensing alone. It would remove only 152 B of about 8 KB of
   SDK-derived glue; the import-lib thunks (3.9 KB) and ordinals stay SDK-derived and cannot be avoided without
   self-made import libs from SDK-extracted ordinals (the same material). A stub is small (`_E32Dll` plus forwarding
   wrappers only if the app calls any `Dll::*`; the map shows them reached only through `edll.o` itself), roughly 0.5-1
   day with a load test on hardware, but carries load-time risk for no real legal gain. **Not recommended** unless the
   owner wants "no SDK object code" as a principle.
6. *Cheap mitigations, recommended:* (i) put the notice "This product includes software licensed from Symbian Ltd (c)
   Symbian Ltd 1998-9" in About and `THIRD_PARTY_NOTICES.md` (strictly required only for redistributable components,
   but states provenance); (ii) no Symbian name/logos in marketing; (iii) document the SDK as an external build
   prerequisite, not shipped and not part of the Corresponding Source; (iv) a GPLv3 section 7 additional permission
   for linking with the ER5 SDK/runtime for PatiSonic's **own** code (not grantable for the Z80 core without its
   author); (v) do not copy the SDK licence text into the repo, only reference it.

Status: **Q1b-5 reduced to a low residual risk**, no further engineering measurement needed. Remaining: explicit owner
sign-off accepting the Symbian licence's silence on distributing products with linked import glue (or legal advice),
plus mitigations (i)-(iv). It gates the first *distributed* binary containing the core, not development.

### 10.1 Phase 0 licensing work items (Q1 = option A)

No relicence request is sent. Planned, to be done in Phase 0/1 (none done in this plan-only task):

1. **Licence boundary:** the core lives in `third_party/z80cpp/` with its own `COPYING` (GPL-3.0 text) and
   unmodified per-file GPL headers; our changes are marked in-file and in `PORTING.md`. MIT files stay MIT as files.
2. **`LICENSE` / new `NOTICE` (or `THIRD_PARTY_NOTICES.md`):** keep MIT for PatiSonic's own sources; state that
   binaries (SIS/`.app`) that include `third_party/z80cpp` are distributed under **GPL-3.0**, listing the
   copyright chain (José Luis Sánchez 2008–2015; deesix C++ port; ZXMetalCircle; PatiSonic modifications) and the
   three recorded commit ids. Do not claim "MIT-only" for the product.
3. **`README.md`:** add a licence section with the same statement, the GPL-3.0 notice for binaries, and the
   no-warranty text; keep the existing QL32 notices link.
4. **Source availability:** GPL-3 section 6 requires the *corresponding source* for each distributed binary
   (complete source plus build scripts: `tools/build*.sh`, `.psioncfg` or its project-local equivalent, port
   script). Plan: publish releases from tagged commits of the public repository and put the repository URL and tag in
   the release notes and README; if binaries are ever hosted separately, link them to the tag (or include a
   written offer). The `.psioncfg` is currently in the separate toolchain repo (Q8): either copy a config into this
   repo or reference a pinned toolchain commit, so that the corresponding source is complete.
5. **In-app/SIS notice:** add a short licence line (for example in the About dialog and the `.pkg` text) naming
   GPL-3.0 and the source URL.
6. **Version wording:** the core is treated as GPL-3.0-only ("GPL 3" headers, no "or later"); do not write
   "GPL-3.0-or-later" anywhere. Never remove upstream headers.
7. **Q1b review (audit in 10.0; Q1b-1/3/4 resolved, remaining Q1b-2 lh5 provenance and Q1b-5 owner sign-off; SDK inspection done):** audit `ay38912.cpp` and other QL32-derived or bundled sources (and their notices in QL32's
   `THIRD_PARTY_NOTICES.md`, currently only linked from a branch) for GPL-3.0 compatibility; record results in
   the notices file. Q1b-2 must be closed (or the lh5 option chosen) and Q1b-5 signed off by the owner before the first distributed binary that contains the core; they do not block development work.
   Wording needed (drafts for Phase 0):
   * `LICENSE`: keep MIT text and append: "Exception to scope: `third_party/z80cpp/` is GPL-3.0-only (see its `COPYING`).
     Binary distributions that include it are licensed under GPL-3.0."
   * QL32 `LICENSE` is already on `zxosg/ql32` `main` (commit `134c20f`); cherry-pick it onto `codex/mod-playback`.
   * `THIRD_PARTY_NOTICES.md` (copied/adapted from QL32 `codex/mod-playback` plus: z80cpp copyright chain, GME and
     ZXAYEMUL as references, LHA/ar002 line if confirmed, zxtune/ST-Sound/OpenMPT/Bulba reference notes, ER5 SDK note).
   * README Credits: replace "MIT license" claims with "Sources MIT; binaries containing the Z80 core are GPL-3.0;
     corresponding source: <repo URL>@<tag>" and keep the QL32 link but also bundle the notices locally.
   * About dialog/SIS text: "GPLv3 binary; source: <URL>. Eikon/RDevSound from the ER5 SDK."
8. **Test/reference data:** Fuse vectors (GPL-2+) and GME (LGPL-2.1) stay out of shipped binaries; GPL-2-only
   material must not be combined into the binary.


9. **lh5 differential test (Q1b-2, planned, host-only, not a rewrite):** `tests/lh5/` compares `src/lh5.cpp` output
   against an independent LH5 implementation (for example Python/`lhasa`/7-Zip decoding of the same archives, built
   outside the tree and never shipped) on the corpus of compressed VTX/YM files plus synthetic streams; it is added
   with the Phase 2 host harness, and the owner attestation draft is in `THIRD_PARTY_NOTICES.md`.

**Phase 0 implemented (2026-12-09, branch `jan-pal-ay-z80-core-plan`):** `third_party/z80cpp/{COPYING,UPSTREAM.md}`
(baseline `bff37d3…`, chain `2b276f0…`, `c4f267e…`), `THIRD_PARTY_NOTICES.md` (z80cpp chain, QL32 MIT, lh5 attestation
draft, ER5/Symbian notice and mitigations (i)-(iii), references), `LICENSE` scope exception, README licence section and
credits (source availability: repository at the release tag), About dialog (GPLv3, source URL, Symbian notice) and an
install-time notice (`epoc/notice.txt`, `FT, TC` in `netbook.pkg`). Mitigation (iv), the section 7 linking permission,
was pending owner wording; it is now resolved (see the follow-up paragraph below). Owner sign-off items remain: lh5 attestation
confirmation and the ER5 SDK sign-off (accepted for Phase 0/1 start per user "yes").

**Phase 1 implemented (2026-12-09, same branch):** pristine `third_party/z80cpp/upstream/`, generator
`tools/port-z80cpp.py` (exact-count transformations P1-P6, `--check` mode), generated `z80.{h,cpp}`/`z80operations.h`,
hand-written `z80_types.h`, `PORTING.md`, and the gate `tools/z80-gate/` (own `.psioncfg`, throw-away DLL stub,
`check.sh`). Acceptance results:

| Criterion | Result |
|---|---|
| Compile + link core on remote ER5 SDK with `-Wall -Werror` | **pass**, 0 errors, 0 warnings |
| No libgcc division/float helpers in `nm -u z80.o` | **pass**; `nm -u` is now **empty** after follow-up fix P7/P8 (see below). Gate negative test with an added `a / b` fails as intended |
| No writable statics / global constructors | **pass**: `.data` 0 B, `.bss` 0 B, no `.ctors`/`.dtors`; `.text` 48,040 B. Negative test (static initialised variable) fails in the gate |
| Endian self-check | **pass** (present): `Z80_LITTLE_ENDIAN` guard plus `Z80RegisterPairLayoutOk()` called by the gate stub; not run on device |
| Port regeneration byte-identical | **pass** (`--check`) |
| Host `g++ -std=gnu++98 -pedantic -Wall -Wextra` | clean |
| Existing PatiSonic app `psion build` | **pass** (`PatiSonic.app` 81,816 B, SIS 87,833 B; the core is not yet linked into the app) |

Notes: GCC 3.0 codegen correctness of the large opcode switch can only be shown on device (ZEXDOC, Phase 6).

**Phase 1 follow-up (2026-12-09, owner decisions):**
1. *Linking permission (iv) resolved:* the owner granted a GPLv3 section 7 additional permission for PatiSonic's **own**
   code (not the Z80 core) to link with the ER5 runtime/SDK; recorded in `LICENSE`, `THIRD_PARTY_NOTICES.md`, README.
2. *Q1b-2 resolved:* owner confirmed the lh5 attestation ("checked, ok"); differential test stays planned (10.1 item 9).
3. *I/O timing:* the core hard-codes no I/O or memory timing; contract row in 4.4 now says 4 T base + bus-defined
   contention, and the `__builtin_delete` and contention findings are in 4.4 / 8.3 item 5.
4. *`__builtin_delete` fix:* applied in `tools/port-z80cpp.py`, not in `upstream/`. P7: `Z80operations` destructor is
   `protected` and non-virtual (ownership rule in `PORTING.md`). **Deviation:** P7 alone did not remove the symbol:
   the reference came from the out-of-line `Z80::~Z80()` (GCC 3.0 emits a deleting-destructor variant), so P8 makes
   `~Z80() {}` inline in `z80.h`. The gate also needed `-Wno-non-virtual-dtor` (GCC 3.0 `-Wall` warns even for a
   protected destructor). Result **[measured]**: `nm -u z80.o` empty, `.text` 48,020 B, `.data`/`.bss` 0, 0 warnings
   under `-Wall -Wno-non-virtual-dtor -Werror`, port `--check` identical; `check.sh` now fails on *any* undefined symbol.

**Phase 2 implemented (2026-12-09, same branch; host harness `tests/z80/`, see its README):** every tool is built
against the ported core (`-std=gnu++98 -Wall -Wextra -pedantic`, 0 warnings) and the pristine upstream (`-std=c++14`);
the core and app sources are untouched (`port --check` identical).

| Acceptance item | Result **[measured]** |
|---|---|
| ZEXDOC | 67/67 `OK`, 0 `ERROR`; ported and pristine outputs byte-identical; 46,734,977,146 T-states, bus-trace hash `4234c7fcf56b6f9a` (both) |
| ZEXALL | 67/67 `OK`; outputs identical; 46,734,977,227 T-states, hash `40e9bdeeb873ec3a` (both) |
| SingleStepTests/z80 (1,604 files, 1,604,000 tests: every unprefixed/CB/ED/DD/FD/DDCB opcode) | registers (incl. WZ, SCF/CCF Q), RAM, total T-states, and ordered bus events with their clocks all pass, **except 5 tests**: `OUT (n),A` (`d3`, `dd d3`, `fd d3`) with n = `FF`, WZ mismatch. Ported and pristine give identical results |
| Differential vs pristine upstream | random states/programs/ports/INT/NMI/HALT: 20,000 x 64 instructions (seed 1), 400,000 x 64 (seeds 7 and 12345): per-run cumulative bus-trace hashes identical |
| Interrupt tests (8.3.2) `intr` | 46/46 on both cores: IM0/1/2 ack timing 13/13/19 T and bus order, NMI 11 T, EI delay, DI, RETN, `LD A,I/R` P/V and 9 T, HALT, INT window, LDIR interrupted mid-block returns to the LDIR, no INT between prefix and opcode (incl. DD DD chains) |
| Contention-hook test (8.3.5) `contention` | 10,885 checks, 0 failures on both cores: AY bus exact contract timing at any clock; Spectrum-48K-style bus callback sequence (kind, addr, value, n) identical to the AY bus, timing differs only when a contended address/port is touched, hand-derived phase cases pass |
| Clean `-std=gnu++98 -pedantic` build | yes |

**Deviation from upstream (not fixed, upstream stays pristine):** `OUT (n),A` computes `WZ = (A<<8) | (n+1)` using
`int` arithmetic, so for n = `0xFF` the carry leaks into WZ bit 8; hardware gives `((n+1) & 0xFF)`. Only WZ (MEMPTR)
is affected, observable via `BIT n,(HL)` flags 3/5 afterwards; ZEXDOC/ZEXALL do not detect it. **Q14:** add port patch
P9 (`(uint8_t)(work8 + 1)`)? Default: yes for the Spectrum emulator, irrelevant for AY playback; it would make the
ported core differ from pristine by exactly these 5 SST cases, which the differential harness must then whitelist.

Harness notes: `testbus.h` uses `#define private public` (harness only) to read `prefixOpcode` and `lastFlagQ`;
the zex runner ends on BDOS 0 or a fetch from 0000h (zexdoc ends with `JP 0`). The `zexdoc.bin`/`zexall.bin`
inputs (Cringle, GPL) are dev-only, listed in `THIRD_PARTY_NOTICES.md`. SST data (MIT) is fetched, not vendored.

**Phase 3 implemented (2026-12-09, same branch; `src/ay_file.{h,cpp}`, `src/ay_machine.{h,cpp}`, host tools in
`tests/ay/`, see its README):** the new sources are MIT/GPL-3.0 as per the licence table (the machine links the GPL
core; the parser is core-independent), C++98, not yet wired into the app build (Phase 4). The Z80 core is unchanged
(`port --check` identical). The five SST `OUT (n),A` WZ cases stay upstream-identical and deferred (Q14, Phase 7).

| Acceptance item | Result **[measured]** |
|---|---|
| Parser rejects malformed input, ASAN/UBSAN clean | `make sanitize`: all truncation lengths of two synthetic files, 2 x 20,000 seeded random mutations, crafted limits (bad tag, zero/out-of-range offsets, block clamp to 64 KB, block past EOF, >256 KB), plus 227 distinct real files (every header-region truncation length and a spread of longer ones) each loaded and run for 3 frames: 0 sanitizer reports, 36 checks, 0 failures |
| Register-write sequence equals the GME oracle | Corpus = 227 distinct local `.ay` files (deduplicated by hash, not committed, Q11), first song, up to 1,500 frames (or as long as GME keeps running): **225 match** (per-frame ordered `(reg,value)` sequences identical); 1 file has a bad `ZXAY` tag and is rejected by both (`803b6cc3`); 1 differs for the reason below. **All 226 loadable files use Spectrum ports, none CPC** (CPC decode is covered by a unit test only, not by real tunes) |
| Deviations listed and explained | see below |
| Zero allocations after init | instrumented global `operator new/delete`: 0 allocations over `load()` + 500 frames + parsing |
| Builds | `-std=gnu++98 -Wall -Wextra -pedantic`: 0 warnings in the new files (the only pedantic note is the pre-existing `long long` in `vtx_engine.h`); ER5 GCC 3.0 compile with PatiSonic flags and `-Wall -Werror` of `z80.cpp`, `ay_file.cpp`, `ay_machine.cpp` (project-local probe outside the repo, same checks as the Phase 1 gate): 0 warnings, `nm -u` empty for all three objects, `.data`/`.bss` empty; `.text` 0x5bc (`ay_file`) and 0x90c (`ay_machine`) bytes before inlined accessors |

**Deviations from GME (all explained):**

1. *Timing offsets.* Per-write offsets within a frame: 0-95 T in 123 files, exactly 224 T in 98 files, and 544, 559
   and 1,227 T (maxima) in 4 files. Cause (measured on one 224 T file with 43+ `LDIR` iterations; GME's `ed_dd_timing`
   table read): GME charges 26 T per repeated and 21 T for the final `LDIR/LDDR/CPIR/OTIR` iteration against 21/16 T
   (our core is SST-verified), so INIT-phase block copies make GME late by about 5 T per iteration. The small offsets
   (e.g. 6 T on the first play write) come from interrupt acknowledge and `HALT` handling: GME skips a `HALT` at the
   INT, charges its own fixed 12 T (+6 for IM2) and has no 32 T INT hold window. Offsets shift whole writes inside one
   frame and never reorder them (the order check passed). Only the 4 large cases exceed the 222 T (one 16 kHz
   slice) tolerance; none is audible-relevant before Phase 4's PCM comparison.
2. *`LD A,R`.* GME does not increment R (its own log: "LD A,R not supported"). `dd47963c.ay` (one `ED 5F`) derives
   a register value from R; we give 115,120,122 and GME 115,115,115. Ours is the hardware behaviour. **Not a bug in
   our machine; the file is excluded from the match count.** (A tune depending on R is rare; no other corpus file
   differs.)
3. *INT delivery.* GME takes the INT at the first instruction boundary at/after the frame boundary and **drops it if
   IFF1 is clear**; our core keeps `INT` active for 32 T (real hardware) so a tune that runs `EI` within 32 T of the
   boundary still takes it. On the corpus the order check showed no difference, but a differently written tune could.
4. *Truncated block table.* GME demands 8 readable bytes before each further block; we need 2 for the address and 6
   for a non-zero entry. Differs only for pathological truncated files (we play more of them).
5. *AY clock.* 1,773,400 Hz (PatiSonic's existing value, Q7) instead of GME's 1,773,450; irrelevant for write traces.
6. *GME driver quirk.* GME stops running the CPU once its silence/length detection ends the track; the oracle driver
   therefore compares up to the frames GME actually produced (one file: 1,306 of 1,500).

**Design decisions made in Phase 3 (all per the plan defaults):** writes go through a fixed 256-entry ring
(`runUntil()` returns early, never overwrites, when it is nearly full; the caller drains); `AyMachine` inherits the
bus privately and has a non-virtual destructor (the bus base's protected non-virtual destructor, P8) and uses
enumerators instead of in-class `static const` members, which GCC 3.0 would have required out-of-class definitions
for (found by the ER5 probe); the register-select OUT creates no event (only data writes do); the first INT is one
period after start; HALT fast-forward and the Ay38912 coupling are Phase 4/6; the RAM fill, stub and register
set-up follow Section 5.2. The beeper is ignored except for the spectrum-mode latch (Q4).

**Tooling:** `tests/ay/ay_trace` (frame boundaries and writes), `build-gme-oracle.sh` (copies a GME checkout given by
`GME_DIR` to a temp dir, patches in trace printing, builds only the AY emulator; GME is LGPL and is **not** vendored or
linked into anything shipped), `run-corpus.sh` + `compare.py`, `make test|sanitize|oracle`.

**Phase 4 implemented (2026-12-09, same branch; `src/ay_player.{h,cpp}`, HALT fast-forward in `AyMachine::runUntil`,
`tools/patisonic.psioncfg`, `tests/ay/test_player.cpp`).**

- `AyPlayer::open/next/failed`: StcPlayer-shaped. Q16.16 slicing (`step = divideWide(cpuHz << 16, rate)` at open; a
  64-bit accumulator; target = `acc >> 16`), so the long-term rate is exact and instruction overshoot is absorbed. After
  each slice the write ring is drained into a 14-byte register image (per-register masks; R14/R15 ignored), handed to the
  unchanged `Ay38912::writeRegisters` once (envelope restart forced when R13 was written) and one `renderSample()` is taken.
  A switch to CPC mode re-clocks the chip (`reset(1 MHz)`) and re-applies the image. Songs end at `length` frames, or after
  a 20-minute cap when length is 0. No fade yet (Q3b is Phase 5). The object is ~66 KB: heap-allocate it once.
- HALT fast-forward (`setFastForward(bool)`, default on): in HALT outside the INT window the clock jumps in 4 T steps to one
  NOP before the frame boundary or target, with R advanced to match; the crossing instruction runs normally.
- Host acceptance (`make -C tests/ay test CORPUS=...`): synthetic golden PCM hash `f1db89fe2f272d03` stable across runs;
  PCM identical to an independent reference (machine alone, own 64-bit slice maths, bare `Ay38912`) on the synthetic tune and
  on 226/226 loadable corpus files (first 1 s each); fast-forward on/off identical (writes, clock, frames, R, halt state)
  on the same files over 500 frames; 0 allocations in `next()`; `-std=gnu++98 -Wall -Wextra -pedantic` clean; Phase 3 tests
  still 36/0.
- ER5: full app `psion build --config tools/patisonic.psioncfg` green, no new warnings; new units compile with
  `-Wall -Wno-non-virtual-dtor -Werror`, link, and `nm -u` shows only cross-unit symbols (no libgcc, no `__builtin_delete`);
  no `.data/.bss/.ctors` content. `port-z80cpp.py --check`: identical. Size delta (units linked, not yet referenced):
  `PatiSonic.app` 81,816 -> 138,540 B (+56,724); `netbook-music.sis` 87,833 -> 144,557 B (+56,724).
- Deviation kept explicit: GME does not increment R for `LD A,R`; we do (as hardware). One corpus file (`dd47963c.ay`)
  differs from GME for that reason only. The five SST `OUT (n),A` WZ mismatches stay upstream-identical (Phase 7, Q14).
- Not validated: CPC decoding on a real file (none available); no on-device speed measurement (Phase 6).
- Build integration: `tools/build.sh`/`build-remote.sh` now ship and compile `z80`, `ay_file`, `ay_machine`, `ay_player`;
  `tools/patisonic.psioncfg` is the project-local copy of the toolchain example (Q8) with the same additions.

**Phase 5 implemented:** `EAy` format (recognizer picks it up via `TrackFormat`), `PlayAy` (heap-allocated `AyPlayer`,
explicit destroy, `KAyPlayerHeap` = 80 KB added to the decode limit). Q3 resolved: each song of a multi-song `.ay`
becomes a queue entry `path.ay?N` (N 1-based; `?` cannot occur in EPOC file names). Helpers `TrackSong/TrackFile/TrackLabel`
strip the suffix for file access, labels and M3U (`path.ay?N` lines round-trip; a plain `.ay` line expands to all songs).
Settings restore uses the stripped path. Q3b resolved: fixed 2 s linear fade after the declared length (or the 20-minute
cap), Q16 integer gain, no division. Results: host `make -C tests/ay test` passes (fade checked, 226 corpus files with 0
mismatches), `port-z80cpp.py --check` identical, full ER5 build green with no warnings, `-Wall -Werror` probe on the AY
units clean, no libgcc/`__builtin_delete` refs. Size: `.app` 138,540 -> 153,428 B, SIS 144,557 -> 159,989 B.
Non-AY player sources untouched. Manual regression checklist (needs device/emulator, not run): browse/open `.ay`,
multi-song expansion, add file/folder, shuffle/next/prev across songs, save/load M3U, stop/pause, settings restore of `?N`.
Known deviations unchanged: GME `LD A,R` difference (dd47963c.ay), 5 SST WZ failures deferred to Phase 7.

**Phase 6 prepared (device runs NOT started):** `tests/z80bench/` holds `AyBench`, one source for host (`make -C tests/z80bench`)
and an EPOC console EXE (`psion build --config tests/z80bench/aybench.psioncfg --project-dir . --out <dir>`; EXE linked
through `steps` because `psion build` only links DLLs). Gate `check.sh` writes `undef.txt`/`sections.txt` and fails on libgcc
helpers, `__builtin*`, `__aeabi`, `__fp` in the core objects (aybench.o may reference only SDK `__builtin_delete` for
CDir/console). Result: 0 warnings on host (`-Wall -Wextra -pedantic`) and ER5; no `.data`/`.bss` in any object;
`AyBench.exe` 90,904 B, `aybench.sis` 108,497 B (dev-only: contains GPL-2.0+ ZEXDOC/ZEXALL, do not distribute).
Host baseline (synthetic tune + one corpus file) hashes match the harness; `summarize.py` evaluates budgets (9.2 step 5).

*Device procedure (owner action; needs explicit approval for any `psion device` use, else copy files manually):*
1. Copy `aybench.sis` (installs `C:\ayz80\AyBench.exe`, `aybench.cfg`, zex bins) and `netbook-music.sis`; copy chosen `.ay`
   files to `C:\ayz80\corpus\` (Q11: corpus not committed). AC power, screen saver off, no other apps; note free RAM.
2. Edit `C:\ayz80\aybench.cfg` if wanted (`micro zex=off|doc|all ay window seconds filtered maxfiles corpus data`); run
   AyBench from Files (Q13: launch unverified); `C:\ayz80.stop` aborts. Log: `C:\ayz80.log`.
3. Fetch the log, then `python3 tests/z80bench/summarize.py ayz80.log hostref.log` (host ref: run the host bench on the same
   corpus). Pass: alu >= 8 MT/s, ZEXDOC completes with no ERROR (Q12), ratio <= 35 %, worst chunk <= 25 ms (+1 tick; 64 Hz
   tick assumed, cross-checked via `wall`), no heap dip, hashes equal host.
4. Phase 5 smoke checks (never run on device): open/browse `.ay`; multi-song expansion; add file/folder; shuffle/next/prev
   across songs; M3U save/load; pause/stop; settings restore of `?N`; 2 s fade; then 4e: 10 min of `.ay` playback, read
   `Playback ... max render ... wait` in `C:\netbook-player.log`: no `KErrTimedOut`, flat min-free heap after minute one.

**Device finding:** a console EXE with a non-zero UID3 is not launchable from the ER5 system shell ("cannot find program");
with UID3 `0` (toolchain console-EXE convention) it launches. `aybench.psioncfg` now uses UID3 `0` (f4d6954). First device run
(`psion device run`): self-test pass, synthetic-tune hash equals host, micro 6.5-11.3 MT/s (alu 8.05), render 18.8 %, worst tick 31 ms;
ZEXDOC ~6.1 MT/s (full run ~2 h) was stopped early, so Q12 needs a device substitute (e.g. `zex=off` or a ZEXDOC subset).

**Q12 resolved (ZEXDOC subset gate).** `zexsel=1,4,8,10-12,13-66` (0-based; 60 of 67 ZEXDOC tests) is the on-device gate. It excludes
the seven heaviest tests (0, 2, 3, 5, 6, 7, 9; ~41 G of the 46.7 G T-states), keeps every instruction group, and costs 5.633 G T
(host: 9.5 s, all OK). On the device it took 912 s = 15.2 min at 6.18 MT/s (target <= 15 min: 1.5 % over). Tests have independent
CRCs, so a subset is a valid gate; the full ZEXDOC/ZEXALL remain host-only (Phase 2). Runbook notes: `C:\ayz80\run.cfg` overrides
`aybench.cfg` (`psion device put` cannot overwrite); `zexdoc.bin` must sit in `C:\ayz80\`; AyBench deletes a stale `C:\ayz80.stop`
at start; the log is locked until the "Done" key press.

**Phase 6 device results** (AyBench3.exe, UID3 0, netBook, `psion device run`, 30 s per tune, 64 Hz tick; log `/tmp/ayz80.dev3.log`):

| Check | Result | Budget | Status |
|---|---|---|---|
| Self-test | pass; sizeof Z80 1104, AyPlayer 69972, AyMachine 69752 | pass | ok |
| Micro nop / alu / ldir / halt | 6.77 / 7.24 / 12.82 / 13.28 MT/s (first run: alu 8.05) | alu >= 8 | **FAIL (7.24; run-to-run spread 7.2-8.05, not yet explained)** |
| ZEXDOC subset | 60 of 60 OK, 0 ERROR, 6.18 MT/s, 912 s | all OK | ok |
| AY hashes (8 corpus + synthetic) | all 9 equal host | equal | ok |
| Synthetic tune | 15.6 % avg, worst tick 16 ms | <= 35 %, <= 25 ms (+1 tick) | ok |
| 008e21d5, 9a31bdfe, dd47963c | 24-26 % avg, worst 31 ms (2 ticks) | same | ok |
| 006cf211 | 23.1 % avg, worst 78 ms (1 chunk) | same | FAIL worst only |
| 7d69e1c9, 99358c51 | 24-26 % avg, worst 47 ms (3 ticks) | same | FAIL worst only |
| aac46e38 | 76.4 % avg (69.7 % in the earlier run), worst 47 ms | same | **FAIL** |
| 192cf5f5 | 96.8 % avg (79.5 % earlier), worst 62 ms | same | **FAIL** |
| Heap | dip ~70 KB (one player), recovers | no growth | ok |

Reading: correctness is established on hardware (hashes, ZEXDOC subset). Throughput budgets are NOT met for the two heaviest
tunes (`aac46e38`, `192cf5f5`: render ratio 70-97 %, i.e. real-time is marginal), and the first run (without ZEXDOC before it) showed the
other six with worst ticks of one tick (16 ms) while the second run, which followed 15 min of ZEXDOC, shows isolated 31-78 ms
spikes; these are most likely PLP/serial or system background activity (other sessions poll the same link), not the core, but this is
unproven. The 8 MT/s alu budget is also missed in this build (7.24). Consequence: PatiSonic on the netBook cannot assume headroom
for the two heavy tunes; Phase 7 options are a lower render rate/`filtered=0`, chunk size tuning, or core hot-path work (no ARM asm
without a separate decision). Remaining for the owner: PatiSonic smoke checklist and 10-minute playback test. Open: Q9, Q11, Q13
(resolved: UID3 0), and a new Q14: accept the budgets as measured, or require Phase 7 optimisation for `aac46e38`/`192cf5f5`?

**Phase 4 needs:** a decision on Q3 (subsong) and Q10 (quantised writes) only if the golden-PCM comparison shows
an audible problem; the `.psioncfg` copy (Q8); and the owner's CPC test file if one exists (none in the corpus).
---------------------------------------------------------------------------------------------------------------

## 11. Open technical questions

| # | Question | Needed by | Default if unanswered |
|---|---|---|---|
| Q1 | ~~Accept GPL-3.0 (A), relicence (B) or switch core (C)?~~ **RESOLVED: A** (owner: "I keep it open source forever. No issue with that. A"). B dropped | — | A |
| Q1b | **Resolved** (all items; see 10.0 table). Previously: **Narrowed** (audit 10.0). Resolved: Q1b-1 (QL32 `main` has MIT LICENSE, `134c20f`), Q1b-3, Q1b-4. Open: Q1b-2 `lh5.cpp` provenance (options in 10.0.2); Q1b-5 residual owner sign-off on SDK glue (10.0.3, measured, not legal advice) | Phase 0 | lh5 option 1 then 2/3; Symbian notice + sign-off |
| Q2 | Vendored ZXMetalCircle copy vs. upstream HEAD + Q patch; who owns the Q-fix provenance statement? | Phase 0 | Vendored copy, three commits recorded |
| Q3 | Multi-song `.ay`: only `firstSong`; or expand into playlist entries; or next/prev subsong keys? Fade after `length`? | Phase 5 | **Resolved**: per-song playlist entries (`?N`) + fixed 2 s fade — Q3b |
| Q4 | Model the beeper (port 0xFE bit 4) as a mixed fourth voice? Requires a beeper edge→sample path outside `Ay38912` | Phase 4 | No (silent) |
| Q5 | Is writing to 0x0000–0x3FFF permitted (GME) or write-protected (spec's "ROM")? | Phase 3 | Writable (GME) |
| Q6 | CPC details: clocks 2.0 MHz CPU / 1.0 MHz AY and PPI-style decode follow GME; verify against the ZXAYEMUL spec/real files. Q6b: should `IN` from the AY read port return register data? | Phase 3 | GME behaviour |
| Q7 | Frame length 70,938 T (GME 3,546,900/50) vs 70,908 T (real 128K); AY clock 1,773,400 (existing) vs 1,773,450 | Phase 3 | GME frame; PatiSonic AY clock |
| Q8 | Where do the `.psioncfg` edits live, given the toolchain repo must not be modified here? | Phase 4 | Project-local copy; PR to toolchain owner (done locally in Phase 4: `tools/patisonic.psioncfg`; toolchain owner to adopt) |
| Q9 | Is the virtual bus acceptable on the SA-1100 or is a devirtualised/inline bus required? | Phase 6 | Keep virtual until measured |
| Q10 | Are quantised-to-sample AY writes audibly sufficient for digidrum/SID-style tunes at 8/16 kHz output? If not, an additive per-register `Ay38912` entry point is needed (a touch of the synth file) | Phase 3/6 | Quantise; escalate with evidence |
| Q11 | Which AY corpus and which oracle (GME build vs ayemul/zxtune dumps) are authoritative for traces? Redistribution rights for test files | Phase 3 | **Done**: locally-held corpus (227 distinct files) and the GME oracle, not committed; no CPC file in the corpus |
| Q12 | On-device ZEXALL duration may be too long; accept ZEXDOC-only as the device gate? | Phase 6 | **Resolved:** ZEXDOC subset `zexsel=1,4,8,10-12,13-66` (60/67), 15.2 min, passed |
| Q14 | Patch the `OUT (n),A` WZ carry (n=0xFF) in the port script (P9)? | Phase 7 (Spectrum) | No change now; decide before Phase 7 |
| Q13 | The psion toolchain's SIS/`run` capabilities are documented as unverified for EXEs; who launches the bench on the device? | Phase 6 | User launches manually |

---------------------------------------------------------------------------------------------------------------

## 12. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| GPL-3.0-only core in an MIT project | Distribution terms of the product change; potential non-compliance if overlooked | Q1 gate, isolated directory, notices, README statement, release checklist |
| Missing upstream `LICENSE` file in `jsanchezv/z80cpp` | Weak provenance for the grant | Reference `Z80Core/LICENSE.md` and ZXMetalCircle's GPL text in `UPSTREAM.md`; optionally suggest the author add a file (no relicence request) |
| Silent big-endian register-pair layout under GCC 3.0 | Totally wrong emulation without any compile diagnostic | Force little-endian; runtime + compile-time self-checks in host and device tests |
| GCC 3.0 optimiser/codegen defects on the huge `switch` bodies | Wrong code that host tests cannot reveal | On-device ZEXDOC (only authoritative gate), `-O2` first, bisect to `-O1` per function if needed |
| Throughput on SA-1100 below estimate | AY playback underruns or UI starvation | HALT fast-forward; measured budgets; then devirtualise (C++), never ARM asm first |
| Quantised AY writes degrade timing-sensitive tunes | Audible mismatch vs GME | Trace tests, Q10 escalation path |
| Hostile/corrupt `.ay` files | Crash, heap exhaustion, endless loop | Bounds-checked parser, fixed buffers, per-sample time slicing, failure corpus under sanitizers |
| Heap sizing (`maximum` heap) | `KErrNoMemory` on large AY (64 KB RAM + 256 KB file + decode) | Raise limit explicitly for `EAy`; log min free heap; consider freeing the input buffer after blocks are copied |
| Build-script drift (unit lists in three places) | Link errors or missed unit | Single checklist in Phase 4 PR; dry-run `psion build --dry-run` |
| Test-data/oracle licensing (GME LGPL, Fuse GPL, z80test) | Contamination if copied into shipped code | Dev-only, out-of-tree, never linked/shipped; no code copied |
| Remote SDK availability (SSH, Wine) | Blocks the GCC 3.0 gate | `psion doctor` precheck; local host gate still catches C++98 violations |
| Toolchain's own caveats (SA-1100 compatibility of arbitrary code "not exhaustively checked") | Unknown illegal-instruction faults | `-march=armv4t -mshort-load-bytes` already in use by PatiSonic; Phase 6 is the proof |

---------------------------------------------------------------------------------------------------------------

## Appendix A — Probe log summary **[measured]**

Rejected by the ER5 `arm-epoc-pe-g++` (GCC 3.0): `<stdint.h>`, `<cstdint>`, `= default`, `auto` deduction,
`enum class`, `Enum::Value` qualification of an unscoped enum, non-static member initialisers (scalar and array),
`override`, `nullptr`, `static_assert`, `__BYTE_ORDER__`-based endianness (macro absent). Accepted: in-class
`const static` integral constants, union-of-struct register pairs, reference parameters, inline members defined
out of line, templates (array-reference helper), pure-virtual interfaces, `new` with `-fcheck-new`, `long long`
shifts, 64-bit arithmetic, integer `/` and `%` (link-time libgcc dependency), non-ASCII comment bytes.
The fully ported `z80.cpp` (≈ 6,000 lines after inlining the headers) compiled in ~2 s to an 80,550-byte object with `-Wall` clean.
Temporary probes lived under `/tmp/gccprobe` and were never added to the repository.

## Appendix B — References

* José Luis Sánchez, `Z80Core` (Java, GPL-3.0) and `z80cpp` (C++ port by deesix), https://github.com/jsanchezv/z80cpp
* ZXMetalCircle (Shaeon), https://github.com/shaeon/ZXMetalCircle — `third_party/z80cpp`, README "Z80 CPU" credit
* Game Music Emu (libgme), `gme/Ay_Emu.cpp`, `Ay_Cpu.cpp` — LGPL-2.1, behavioural reference only
* ZXAYEMUL file format description (Project AY)
* Z80 test material: ZEXDOC/ZEXALL (Frank Cringle / Yaze, with Ian Bartholomew / J.G. Harston adaptations), SingleStepTests/z80 (MIT), Fuse z80 test vectors, Patrik Rak's z80test
* psion-toolchain: `docs/build-guide.md`, `docs/verification-status.md`, `docs/plp-guide.md`, `examples/patisonic/.psioncfg`

## Q14 optimisation: static bus (Q9 resolved)

Decision (user): optimise with C++-level changes only. Done: port patch P9 (`Z80_BUS_CLASS`), `AyMachine` no longer derives from `Z80operations`, bus callbacks inline, `z80.cpp` is unity-included in `ay_machine.cpp` (no separate `z80.o`; build lists updated). AyBench now drives `AyMachine` (ZEXDOC/micro via test accessors). The pristine virtual core is still gated by `tools/z80-gate`.

Host verification: `tests/ay` 36 checks pass, golden hash unchanged; `tests/z80 quick` (diff, contention) pass; `port-z80cpp.py --check` identical; ZEXDOC 67/67 OK; all 9 AY hashes match. Note ZEXDOC total T-states is 4 lower (fetch at address 0 no longer executed).

| Host ms per 30 s | before | after |
|---|---|---|
| aac46e38 | 217 | 127 |
| 192cf5f5 | 244 | 139 |

Host speed-up ≈1.75x. Device: ER5 build is clean (0 warnings, `check.sh` passes) as `AyBench4.exe` + `run4.cfg` (micro + AY only), but the device was unreachable (`no EPOC device connected`) so it is NOT yet run. Expectation: ≈1.75x gives about 44% (aac46e38) and 55% (192cf5f5) — likely still above the 35% budget. Decision needed after the device run: accept, or Phase 7 idle-loop detection / further C++ hot-path work.
