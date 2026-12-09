// Differential test driver: runs pseudo-random machine states/programs and prints a hash of every bus callback
// (kind, address, value, idle count, clock) plus the full register state after every instruction.
// Build against ported and pristine cores and diff the output. Usage: diff [programs] [instructions] [seed]
#include <stdlib.h>
#include "testbus.h"

static uint32_t s;
static uint32_t rnd() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }

static uint64_t mix(uint64_t h, uint32_t v) { return (h ^ v) * FNV_PRIME; }

static uint64_t stateHash(Z80 &c, uint64_t h) {
    h = mix(h, c.getRegAF()); h = mix(h, c.getRegBC()); h = mix(h, c.getRegDE()); h = mix(h, c.getRegHL());
    h = mix(h, c.getRegAFx()); h = mix(h, c.getRegBCx()); h = mix(h, c.getRegDEx()); h = mix(h, c.getRegHLx());
    h = mix(h, c.getRegIX()); h = mix(h, c.getRegIY()); h = mix(h, c.getRegSP()); h = mix(h, c.getRegPC());
    h = mix(h, c.getRegI()); h = mix(h, c.getRegR()); h = mix(h, c.getMemPtr());
    h = mix(h, (c.isIFF1() ? 1u : 0u) | (c.isIFF2() ? 2u : 0u) | (c.isHalted() ? 4u : 0u) |
               (c.isPendingEI() ? 8u : 0u) | (c.isNMI() ? 16u : 0u) | ((uint32_t)c.getIM() << 8));
    return h;
}

int main(int argc, char **argv) {
    unsigned programs = argc > 1 ? (unsigned)atoi(argv[1]) : 100000;
    unsigned instrs = argc > 2 ? (unsigned)atoi(argv[2]) : 64;
    s = argc > 3 ? (uint32_t)atoi(argv[3]) : 2463534242u;
    if (s == 0) s = 1;
    TestBus *bus = new TestBus;
    Z80 *cpu = new Z80(bus);
    uint64_t total = FNV_BASIS;
    for (unsigned p = 0; p < programs; p++) {
        bus->clear();
        for (int i = 0; i < 65536; i += 4) {
            uint32_t r = rnd();
            bus->ram[i] = (uint8_t)r; bus->ram[i + 1] = (uint8_t)(r >> 8);
            bus->ram[i + 2] = (uint8_t)(r >> 16); bus->ram[i + 3] = (uint8_t)(r >> 24);
        }
        for (int i = 0; i < 65536; i += 4) {
            uint32_t r = rnd();
            bus->ports[i] = (uint8_t)r; bus->ports[i + 1] = (uint8_t)(r >> 8);
            bus->ports[i + 2] = (uint8_t)(r >> 16); bus->ports[i + 3] = (uint8_t)(r >> 24);
        }
        bus->rng = rnd() | 1;
        bus->intRandom = (rnd() & 3) == 0;
        cpu->reset();
        cpu->setRegAF(rnd()); cpu->setRegBC(rnd()); cpu->setRegDE(rnd()); cpu->setRegHL(rnd());
        cpu->setRegAFx(rnd()); cpu->setRegBCx(rnd()); cpu->setRegDEx(rnd()); cpu->setRegHLx(rnd());
        cpu->setRegIX(rnd()); cpu->setRegIY(rnd()); cpu->setRegSP(rnd()); cpu->setRegPC(rnd());
        cpu->setRegI(rnd()); cpu->setRegR(rnd()); cpu->setMemPtr(rnd());
        cpu->setIFF1((rnd() & 1) != 0); cpu->setIFF2((rnd() & 1) != 0);
        cpu->setIM(static_cast<Z80::IntMode>(rnd() % 3));
        if ((rnd() & 15) == 0) cpu->setHalted(true);
        uint64_t h = FNV_BASIS;
        for (unsigned i = 0; i < instrs; i++) {
            if ((rnd() & 255) == 0) cpu->triggerNMI();
            cpu->execute(); // single calls: prefix bytes and interrupts are exercised at every boundary
            h = stateHash(*cpu, h);
        }
        h = mix(h, (uint32_t)bus->hash); h = mix(h, (uint32_t)(bus->hash >> 32));
        h = mix(h, (uint32_t)bus->tstates);
        total = mix(total, (uint32_t)h); total = mix(total, (uint32_t)(h >> 32));
        if (p % 10000 == 9999 || p + 1 == programs)
            printf("programs=%u hash=%08lx%08lx\n", p + 1, (unsigned long)(total >> 32), (unsigned long)(total & 0xffffffffu));
    }
    delete cpu; delete bus;
    return 0;
}
