// Phase 1 build gate for third_party/z80cpp: forces the core to be compiled and linked on the ER5 toolchain.
// Not part of PatiSonic and never shipped. C++98 only; no writable statics; no allocation except one up-front block.
#include <e32std.h>
#include "z80.h"

class GateBus : public Z80operations
    {
public:
    GateBus() : iClock(0) {}
    virtual uint8_t fetchOpcode(uint16_t aAddr) { iClock += 4; return iMem[aAddr]; }
    virtual uint8_t peek8(uint16_t aAddr) { iClock += 3; return iMem[aAddr]; }
    virtual void poke8(uint16_t aAddr, uint8_t aValue) { iClock += 3; iMem[aAddr] = aValue; }
    virtual uint16_t peek16(uint16_t aAddr)
        {
        uint16_t lo = peek8(aAddr);
        uint16_t hi = peek8((uint16_t)(aAddr + 1));
        return (uint16_t)(lo | (hi << 8));
        }
    virtual void poke16(uint16_t aAddr, RegisterPair aWord)
        {
        poke8(aAddr, aWord.byte8.lo);
        poke8((uint16_t)(aAddr + 1), aWord.byte8.hi);
        }
    virtual uint8_t inPort(uint16_t) { iClock += 4; return 0xff; }
    virtual void outPort(uint16_t, uint8_t) { iClock += 4; }
    virtual void addressOnBus(uint16_t, int32_t aStates) { iClock += aStates; }
    virtual void interruptHandlingTime(int32_t aStates) { iClock += aStates; }
    virtual bool isActiveINT() { return false; }
    uint8_t iMem[65536];
    uint32_t iClock;
    };

// Returns KErrNone when the core runs a small program with the expected result.
EXPORT_C TInt Z80GateRun()
    {
    if (!Z80RegisterPairLayoutOk())
        return KErrCorrupt;
    GateBus* bus = new GateBus;
    if (!bus)
        return KErrNoMemory;
    for (TInt i = 0; i < 65536; i++)
        bus->iMem[i] = 0;
    // LD A,5 ; ADD A,A ; LD B,A ; INC B ; JR $ (loops)
    static const uint8_t KProg[] = { 0x3e, 0x05, 0x87, 0x47, 0x04, 0x18, 0xfe };
    for (TInt j = 0; j < 7; j++)
        bus->iMem[j] = KProg[j];
    TInt r = KErrNone;
        {
        Z80 cpu(bus);
        for (TInt k = 0; k < 16; k++)
            cpu.execute();
        if (cpu.getRegA() != 10 || cpu.getRegB() != 11 || cpu.getRegPC() != 5)
            r = KErrGeneral;
        }
    delete bus;
    return r;
    }

GLDEF_C TInt E32Dll(TDllReason)
    {
    return KErrNone;
    }
