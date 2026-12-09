# Z80 core host verification (Phase 2)

Dev-time only; nothing here is linked into PatiSonic. `make quick` (about a minute), `make zex`, `make sst`.
Each tool is built twice from the same source: against the ported core (`-std=gnu++98 -Wall -Wextra -pedantic`)
and the pristine upstream core (`-std=c++14`), and the results are compared.

| Tool | Purpose |
|---|---|
| `zex` | CP/M runner for ZEXDOC/ZEXALL; prints T-states and a bus-trace hash |
| `diff` | random machine states, programs, ports, INT/NMI/HALT; cumulative bus-trace hash |
| `sst` | SingleStepTests/z80: registers, RAM, T-states, ordered bus events with clocks |
| `intr` | interrupt contract tests (IM0/1/2, NMI, EI delay, RETN, HALT, prefix atomicity, LDIR) |
| `contention` | Spectrum-style contention bus vs AY bus; see plan 8.3 item 5 |

SST data (MIT, not vendored):
`git clone --depth 1 https://github.com/SingleStepTests/z80 /tmp/sst && python3 sst_convert.py /tmp/sst/v1 /tmp/sst-txt`
(check the script header for exact arguments).

`testbus.h` uses `#define private public` around the core headers so tests can read `prefixOpcode`
and `lastFlagQ`. That is acceptable only in this harness.
