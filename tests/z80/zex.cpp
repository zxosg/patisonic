// CP/M ZEXDOC/ZEXALL runner. Usage: zex <file.bin>. BDOS 2/9 print; BDOS 0 or a fetch from 0000h (warm boot) ends. Last lines: TSTATES, TRACEHASH.
#include <iostream>
#include <fstream>
#include "testbus.h"

class ZexBus : public TestBus {
public:
    Z80 *cpu;
    bool finish;
    ZexBus() : cpu(0), finish(false) {}
    virtual uint8_t fetchOpcode(uint16_t address) {
        uint8_t op = TestBus::fetchOpcode(address);
        if (address == 0x0005) bdos();
        if (address == 0x0000) finish = true; // CP/M warm boot: zexdoc ends with JP 0
        return op;
    }
    void bdos() {
        switch (cpu->getRegC()) {
        case 0: finish = true; break;
        case 2: putchar((char)cpu->getRegE()); break;
        case 9: {
            uint16_t a = cpu->getRegDE();
            while (ram[a] != '$') putchar((char)ram[a++]);
            fflush(stdout);
            break;
        }
        default: printf("BDOS call %u\n", (unsigned)cpu->getRegC()); finish = true;
        }
    }
};

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: zex file.bin\n"); return 2; }
    std::ifstream f(argv[1], std::ios::in | std::ios::binary | std::ios::ate);
    if (!f.is_open()) { fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
    std::streamoff size = f.tellg();
    f.seekg(0, std::ios::beg);
    ZexBus *bus = new ZexBus;
    Z80 *cpu = new Z80(bus);
    bus->cpu = cpu;
    f.read((char *)&bus->ram[0x100], size);
    cpu->reset();
    cpu->setRegPC(0x0100);
    bus->ram[5] = 0xC9;                                         // RET (BDOS stub)
    while (!bus->finish) cpu->execute();
    printf("\nTSTATES %lu\nTRACEHASH %08lx%08lx\n", (unsigned long)bus->tstates,
           (unsigned long)(bus->hash >> 32), (unsigned long)(bus->hash & 0xffffffffu));
    delete cpu;
    delete bus;
    return 0;
}
