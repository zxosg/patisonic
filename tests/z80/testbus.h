// Host test bus for the Z80 core (Phase 2). Implements the bus contract of docs/AY_IMPLEMENTATION.md 4.4:
//   fetchOpcode 4 T, peek8/poke8 3 T, inPort/outPort 4 T, addressOnBus n T, interruptHandlingTime n T,
//   peek16/poke16 = two byte cycles (low byte first). Extra wait states come from the virtual wait() hook, which
//   is how a Spectrum bus adds contention; the base class adds none (AY machine behaviour).
// The same file is compiled against the ported core (-std=gnu++98 -pedantic) and the pristine upstream core
// (-std=c++14), so it must stay C++98.
#ifndef TESTBUS_H
#define TESTBUS_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#define private public // tests read prefixOpcode; harness only, never in the library
#include "z80.h"
#include "z80operations.h"
#undef private

#define FNV_BASIS ((((uint64_t)0xcbf29ce4u) << 32) | 0x84222325u)
#define FNV_PRIME ((((uint64_t)0x100u) << 32) | 0x1b3u)

enum { EV_FETCH = 0, EV_RD = 1, EV_WR = 2, EV_IN = 3, EV_OUT = 4, EV_IDLE = 5, EV_INTT = 6 };

struct Event {
    uint8_t kind;
    uint16_t addr;
    uint8_t val;
    uint16_t n;       // idle/interrupt T-states
    uint64_t clock;   // clock at callback entry
};

class TestBus : public Z80operations {
public:
    uint8_t ram[65536];
    uint8_t ports[65536];
    uint64_t tstates;
    uint64_t hash;
    bool recording;
    std::vector<Event> log;
    uint64_t intFrom, intTo; // INT level is active while intFrom <= tstates < intTo
    bool intAlways;
    bool intRandom;          // differential tests: pseudo-random INT level per query
    uint32_t rng;

    TestBus() { clear(); }
    virtual ~TestBus() {}

    void clear() {
        memset(ram, 0, sizeof ram);
        memset(ports, 0, sizeof ports);
        tstates = 0;
        hash = FNV_BASIS;
        recording = false;
        log.clear();
        intFrom = intTo = 0;
        intAlways = false;
        intRandom = false;
        rng = 12345;
    }

    // Extra T-states for a cycle (contention). kind is an EV_* value, addr the address/port.
    virtual uint32_t wait(int kind, uint16_t addr) { (void)kind; (void)addr; return 0; }

    void note(int kind, uint16_t addr, uint8_t val, uint16_t n) {
        uint64_t h = hash;
        h = (h ^ (uint64_t)kind) * FNV_PRIME;
        h = (h ^ addr) * FNV_PRIME;
        h = (h ^ val) * FNV_PRIME;
        h = (h ^ n) * FNV_PRIME;
        h = (h ^ (tstates & 0xffffffffu)) * FNV_PRIME;
        hash = h;
        if (recording) {
            Event e;
            e.kind = (uint8_t)kind; e.addr = addr; e.val = val; e.n = n; e.clock = tstates;
            log.push_back(e);
        }
    }

    virtual uint8_t fetchOpcode(uint16_t address) {
        uint8_t v = ram[address];
        note(EV_FETCH, address, v, 0);
        tstates += 4 + wait(EV_FETCH, address);
        return v;
    }
    virtual uint8_t peek8(uint16_t address) {
        uint8_t v = ram[address];
        note(EV_RD, address, v, 0);
        tstates += 3 + wait(EV_RD, address);
        return v;
    }
    virtual void poke8(uint16_t address, uint8_t value) {
        note(EV_WR, address, value, 0);
        tstates += 3 + wait(EV_WR, address);
        ram[address] = value;
    }
    virtual uint16_t peek16(uint16_t address) {
        uint8_t lsb = peek8(address);
        uint8_t msb = peek8((uint16_t)(address + 1));
        return (uint16_t)((msb << 8) | lsb);
    }
    virtual void poke16(uint16_t address, RegisterPair word) {
        poke8(address, word.byte8.lo);
        poke8((uint16_t)(address + 1), word.byte8.hi);
    }
    virtual uint8_t inPort(uint16_t port) {
        uint8_t v = ports[port];
        note(EV_IN, port, v, 0);
        tstates += 4 + wait(EV_IN, port);
        return v;
    }
    virtual void outPort(uint16_t port, uint8_t value) {
        note(EV_OUT, port, value, 0);
        tstates += 4 + wait(EV_OUT, port);
        ports[port] = value;
    }
    virtual void addressOnBus(uint16_t address, int32_t n) {
        note(EV_IDLE, address, 0, (uint16_t)n);
        tstates += (uint64_t)n + wait(EV_IDLE, address);
    }
    virtual void interruptHandlingTime(int32_t n) {
        note(EV_INTT, 0, 0, (uint16_t)n);
        tstates += (uint64_t)n;
    }
    virtual bool isActiveINT() {
        if (intRandom) {
            rng = rng * 1664525u + 1013904223u;
            return (rng >> 28) < 3;
        }
        return intAlways || (tstates >= intFrom && tstates < intTo);
    }
};

// Execute one whole instruction (consumes DD/FD/ED prefix bytes, which are separate execute() calls).
static inline void stepInstruction(Z80 &cpu) {
    do {
        cpu.execute();
    } while (cpu.prefixOpcode != 0);
}

#endif
