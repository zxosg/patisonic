# Porting z80cpp to the EPOC32 R5 (GCC 3.0) toolchain

`z80.cpp`, `z80.h` and `z80operations.h` in this directory are **generated** from `upstream/` by
`tools/port-z80cpp.py` (Python 3, host only). `z80_types.h` is hand-written. Never edit the generated files; change the
script and regenerate. `python3 tools/port-z80cpp.py --check` fails if the committed files differ from a fresh port.
Each transformation must match an exact number of times, so an upstream change that moves a construct fails loudly.
No algorithmic change is made.

| # | Upstream construct | GCC 3.0 result | Port |
|---|---|---|---|
| P1 | `#include <cstdint>` (z80.h, z80operations.h) | no such file | `#include "z80_types.h"` (typedefs with the same names; host builds use `<stdint.h>`) |
| P2 | `#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__` register-pair union | both macros undefined, so big-endian layout is silently chosen | little-endian layout only; `z80_types.h` defines `Z80_LITTLE_ENDIAN` or stops the build; `Z80RegisterPairLayoutOk()` is a runtime check the bus owner calls once |
| P3 | `= default` on `Z80operations()`, `~Z80operations()`, `Z80::~Z80()` | parse error | empty bodies `{}` |
| P4 | `auto res = static_cast<int16_t>(...)` (3x), `auto offset = static_cast<int8_t>(...)` (6x) | error | explicit `int16_t` / `int8_t` |
| P5 | `IntMode::IM0/IM1/IM2` on an unscoped enum (5x) | error | bare `IM0/IM1/IM2` |
| P6 | non-static member initialisers (`prefixOpcode`, `ffIFF1`, `ffIFF2`, `pendingEI`, `activeNMI`, `modeINT`, `halted`, `pinReset`, four 256-byte flag tables) | error / would turn the tables into statics | initialisers removed; the same values are set at the start of the `Z80` constructor |
| P7 | `virtual ~Z80operations() = default;` | virtual dtor makes GCC 3.0 emit a deleting variant | `protected:` non-virtual `~Z80operations() {}` |
| P8 | `Z80::~Z80();` + `Z80::~Z80() = default;` | the out-of-line dtor references `__builtin_delete` (undefined symbol) | `~Z80() {}` inline in `z80.h`, definition removed from `z80.cpp` |
| P9 | `Z80operations *Z80opsImpl` (virtual bus) | optional static bus: when `Z80_BUS_CLASS` is defined the core calls the integrator class directly (no vtable), so bodies inline | `z80.h` forward-declares the class; `z80.cpp` is compiled inside the integrator TU (`#include "z80.cpp"` in `ay_machine.cpp`). Without the macro output is the virtual core |

Ownership rule (P7): `Z80operations` has a protected non-virtual destructor, so it cannot be deleted through a
`Z80operations*`. The owner of a bus object destroys it through its concrete type, or keeps it on the stack/as a member.
`Z80` never owns or deletes its bus. The gate compiles with `-Wno-non-virtual-dtor` because GCC 3.0 `-Wall` warns about
the interface even though the destructor is protected.

Timing: the core has no clock and no hard-coded I/O or memory timing; the bus adds T-states in every callback (see
`docs/AY_IMPLEMENTATION.md` 4.4), so contention can be applied per address/port by a Spectrum bus.

Coding rules for new code that uses the core: C++98 subset (no `override`, `nullptr`, `enum class`, `static_assert`,
`auto`, `= default`, in-class initialisers, `<cstdint>`, `std::`); no writable statics or global constructors; no
floating point or division on the execution path; no allocation while rendering.

Gate: `tools/z80-gate/` builds the core with the PatiSonic flags plus `-Wall -Werror` and links it into a throw-away
DLL on the remote ER5 SDK: `psion build --config tools/z80-gate/z80-gate.psioncfg --project-dir . --out /tmp/z80gate`.
`tools/z80-gate/check.sh` runs inside that build and fails on libgcc division/float helpers in `nm -u`, on non-empty
`.data`, `.bss`, `.ctors` or `.dtors` in the core object, and fails on any undefined symbol in `nm -u` (the core must be self-contained); it prints the section sizes.
