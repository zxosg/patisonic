// AyBench: Phase 6 benchmark for the shared Z80 core and the AY player (docs/AY_IMPLEMENTATION.md, section 9).
// One source for the host (Linux baseline, section 9.1) and the EPOC32 console EXE (section 9.2).
// It writes raw key=value log lines; every derived figure (MT/s, render ratio, budgets) is computed off-device by
// summarize.py, so the EXE needs no division and no floating point. C++98, no STL, no exceptions, no writable statics.
//
// Workloads: selftest | micro (nop, alu, ldir, halt) | zex (ZEXDOC/ZEXALL through a CP/M shim) | ay (corpus render).
// Optional configuration file (EPOC: C:\ayz80\aybench.cfg, host: argv[1]); lines "key=value":
//   micro=0|1  zex=off|doc|all  ay=0|1  window=<seconds per micro workload>  seconds=<audio seconds per tune>
//   filtered=0|1  maxfiles=<n>  corpus=<dir>  data=<dir with zexdoc.bin/zexall.bin>
// Stop early by creating C:\ayz80.stop (EPOC) or ./ayz80.stop (host); checked about once per emulated million T.
#ifdef __EPOC32__
#include <e32std.h>
#include <e32cons.h>
#include <f32file.h>
// The ER5 toolchain build has no <string.h>: minimal local versions (also used by synth.h).
static void* memset(void* d, int v, unsigned n) { unsigned char* p = static_cast<unsigned char*>(d); while (n--) *p++ = (unsigned char)v; return d; }
static void* memcpy(void* d, const void* s, unsigned n) {
    unsigned char* p = static_cast<unsigned char*>(d); const unsigned char* q = static_cast<const unsigned char*>(s);
    while (n--) *p++ = *q++;
    return d;
}
static unsigned strlen(const char* s) { unsigned n = 0; while (s[n]) ++n; return n; }
static int strcmp(const char* a, const char* b) { while (*a && *a == *b) { ++a; ++b; } return (unsigned char)*a - (unsigned char)*b; }
static char* strcpy(char* d, const char* s) { char* r = d; while ((*d++ = *s++) != 0) {} return r; }
static char* strcat(char* d, const char* s) { strcpy(d + strlen(d), s); return d; }
#else
#include <string.h>
#endif
#include "ay_player.h"
#include "audio_output.h"
#include "synth.h"   // tests/ay/synth.h: the built-in synthetic tune

#ifndef __EPOC32__
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <dirent.h>
#endif

enum {
    kLineMax = 220,
    kNameMax = 40,
    kMaxFiles = 400,
    kChunk = 400,                 // A-law bytes per 50 ms chunk at 8 kHz (as PlayTrack)
    kMaxFile = 256 * 1024
};

// Decimal/hex formatting without division.
class Line {
public:
    Line() : n_(0) { b_[0] = 0; }
    Line& s(const char* t) { while (*t && n_ < kLineMax - 1) b_[n_++] = *t++; b_[n_] = 0; return *this; }
    Line& u(unsigned v) {
        static const unsigned p[10] = {1000000000u, 100000000u, 10000000u, 1000000u, 100000u, 10000u, 1000u, 100u, 10u, 1u};
        bool started = false;
        for (int i = 0; i < 10; ++i) {
            unsigned d = 0;
            while (v >= p[i]) { v -= p[i]; ++d; }
            if (d || started || i == 9) { started = true; char c[2] = {char('0' + d), 0}; s(c); }
        }
        return *this;
    }
    Line& h(unsigned v) {
        for (int sh = 28; sh >= 0; sh -= 4) { char c[2] = {"0123456789abcdef"[(v >> sh) & 15], 0}; s(c); }
        return *this;
    }
    Line& kv(const char* key, unsigned v) { return s(" ").s(key).s("=").u(v); }
    Line& kh(const char* key, unsigned v) { return s(" ").s(key).s("=").h(v); }
    Line& ks(const char* key, const char* v) { return s(" ").s(key).s("=").s(v); }
    const char* text() const { return b_; }
private:
    char b_[kLineMax];
    int n_;
};

struct Config {
    bool micro, ay, filtered;
    int zex;                       // 0 off, 1 ZEXDOC, 2 ZEXALL
    unsigned window, seconds, maxFiles;
    char corpus[96], data[96], zexsel[160];
    Config() : micro(true), ay(true), filtered(true), zex(1), window(10), seconds(60), maxFiles(kMaxFiles) {
        zexsel[0] = 0;
#ifdef __EPOC32__
        strcpy(corpus, "C:\\ayz80\\");
        strcpy(data, "C:\\ayz80\\");
#else
        strcpy(corpus, "corpus/");
        strcpy(data, "data/");
#endif
    }
};

class Bench;

// Flat 64 KB bus: base T-states only (fetch 4, memory 3, port 4), no contention. Same contract as the AY machine.
class BenchBus : public Z80operations {
public:
    BenchBus() : t(0) { memset(ram, 0, sizeof ram); }
    ~BenchBus() {}
    virtual uint8_t fetchOpcode(uint16_t a) { t += 4; return ram[a]; }
    virtual uint8_t peek8(uint16_t a) { t += 3; return ram[a]; }
    virtual void poke8(uint16_t a, uint8_t v) { t += 3; ram[a] = v; }
    virtual uint16_t peek16(uint16_t a) {
        t += 6;
        return uint16_t(ram[a] | (ram[uint16_t(a + 1)] << 8));
    }
    virtual void poke16(uint16_t a, RegisterPair w) {
        t += 6;
        ram[a] = w.byte8.lo;
        ram[uint16_t(a + 1)] = w.byte8.hi;
    }
    virtual uint8_t inPort(uint16_t) { t += 4; return 0xFF; }
    virtual void outPort(uint16_t, uint8_t) { t += 4; }
    virtual void addressOnBus(uint16_t, int32_t w) { t += unsigned(w); }
    virtual void interruptHandlingTime(int32_t w) { t += unsigned(w); }
    virtual bool isActiveINT() { return false; }
    Byte ram[65536];
    unsigned t;
};

// CP/M shim for ZEXDOC/ZEXALL (BDOS 2 and 9 print, BDOS 0 or a fetch from 0 ends), as tests/z80/zex.cpp.
class ZexBus : public BenchBus {
public:
    ZexBus() : cpu(0), owner(0), finish(false), n(0) {}
    ~ZexBus() {}
    virtual uint8_t fetchOpcode(uint16_t a);
    void put(char c);
    Z80* cpu;
    Bench* owner;
    bool finish;
    char text[kLineMax];
    int n;
};

class Bench {
public:
    Bench() : tickHz_(0), window_(0) {}
    bool open();
    void close();
    void run();
    void readConfigFile(const char* path) { readConfig(path); }
    void readConfigDefault();
    void emit(Line& l);
    void zexLine(const char* text, unsigned t);

private:
    // Platform layer.
    unsigned ticks();
    unsigned wall();
    bool stopRequested();
    Byte* readFile(const char* path, unsigned max, unsigned& size);
    unsigned listDir(const char* dir, char (*names)[kNameMax], unsigned max);
    unsigned heapFree();
    void readConfig(const char* path);
    void setKey(const char* key, const char* value);
    // Workloads.
    void selfTest();
    void micro(const char* name);
    void zex(const char* file);
    void selectTests(Byte* ram);
    void aySuite();
    void ayRender(const char* name, const Byte* data, unsigned size);
    static unsigned number(const char* v);

    Config cfg_;
    unsigned tickHz_;
    unsigned window_;
    unsigned startWall_;
    unsigned zexStartTicks_;
    bool stop_;
#ifdef __EPOC32__
    RFs fs_;
    RFile log_;
    CConsoleBase* console_;
    TTime start_;
#else
    FILE* log_;
#endif
};

static bool ReadAy(void* player, Sample& sample) { return static_cast<AyPlayer*>(player)->next(sample); }

static unsigned Hash(unsigned h, unsigned byte) { return (h ^ byte) * 16777619u; }

#ifdef __EPOC32__
static void NarrowToName(const char* s, TFileName& name) {
    name.Zero();
    while (*s && name.Length() < name.MaxLength())
        name.Append(TChar(*s++));
}
#endif

bool Bench::open() {
    stop_ = false;
    zexStartTicks_ = 0;
#ifdef __EPOC32__
    tickHz_ = 64;
    console_ = 0;
    if (fs_.Connect() != KErrNone)
        return false;
    fs_.MkDirAll(_L("C:\\ayz80\\"));
    fs_.Delete(_L("C:\\ayz80.stop")); // a stale stop file would end the run at once
    if (log_.Replace(fs_, _L("C:\\ayz80.log"), EFileWrite) != KErrNone)
        return false;
    TRAPD(err, console_ = Console::NewL(_L("AyBench"), TSize(KConsFullScreen, KConsFullScreen)));
    if (err != KErrNone)
        console_ = 0;
    start_.HomeTime();
#else
    tickHz_ = 1000;
    log_ = fopen("ayz80.log", "w");
    if (!log_)
        return false;
#endif
    startWall_ = wall();
    return true;
}

void Bench::close() {
#ifdef __EPOC32__
    log_.Close();
    if (console_) {
        console_->Write(_L("Done. See C:\\ayz80.log. Press a key.\n"));
        console_->Getch();
        delete console_;
    }
    fs_.Close();
#else
    fclose(log_);
#endif
}

void Bench::emit(Line& l) {
    const char* t = l.text();
#ifdef __EPOC32__
    const unsigned n = unsigned(strlen(t));
    TPtrC8 line(reinterpret_cast<const TUint8*>(t), n);
    log_.Write(line);
    log_.Write(_L8("\r\n"));
    log_.Flush();
    if (console_) {
        TBuf<kLineMax> wide;
        wide.Copy(line);
        wide.Append(_L("\n"));
        console_->Write(wide);
    }
#else
    fputs(t, log_);
    fputc('\n', log_);
    fflush(log_);
    puts(t);
    fflush(stdout);
#endif
}

unsigned Bench::ticks() {
#ifdef __EPOC32__
    return User::TickCount();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return unsigned(ts.tv_sec) * 1000u + unsigned(ts.tv_nsec / 1000000);
#endif
}

unsigned Bench::wall() {
#ifdef __EPOC32__
    TTime now;
    now.HomeTime();
    TTimeIntervalSeconds s;
    now.SecondsFrom(start_, s);
    return unsigned(s.Int());
#else
    return unsigned(time(0));
#endif
}

bool Bench::stopRequested() {
    if (stop_)
        return true;
#ifdef __EPOC32__
    TEntry entry;
    stop_ = fs_.Entry(_L("C:\\ayz80.stop"), entry) == KErrNone;
#else
    FILE* f = fopen("ayz80.stop", "r");
    if (f) { fclose(f); stop_ = true; }
#endif
    return stop_;
}

Byte* Bench::readFile(const char* path, unsigned max, unsigned& size) {
    size = 0;
#ifdef __EPOC32__
    TFileName name;
    NarrowToName(path, name);
    RFile f;
    if (f.Open(fs_, name, EFileRead | EFileShareReadersOnly) != KErrNone)
        return 0;
    TInt length = 0;
    Byte* buffer = 0;
    if (f.Size(length) == KErrNone && length > 0 && unsigned(length) <= max)
        buffer = static_cast<Byte*>(User::Alloc(length));
    if (buffer) {
        TPtr8 data(buffer, 0, length);
        if (f.Read(data) == KErrNone && data.Length() == length) {
            size = unsigned(length);
        } else {
            User::Free(buffer);
            buffer = 0;
        }
    }
    f.Close();
    return buffer;
#else
    FILE* f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    Byte* buffer = 0;
    if (length > 0 && unsigned(length) <= max)
        buffer = static_cast<Byte*>(malloc(length));
    if (buffer && fread(buffer, 1, length, f) == size_t(length)) {
        size = unsigned(length);
    } else {
        free(buffer);
        buffer = 0;
    }
    fclose(f);
    return buffer;
#endif
}

static void FreeBuffer(Byte* p) {
#ifdef __EPOC32__
    User::Free(p);
#else
    free(p);
#endif
}

static void* AllocBlock(unsigned n) {
#ifdef __EPOC32__
    return User::Alloc(n);
#else
    return malloc(n);
#endif
}

static void FreeBlock(void* p) { FreeBuffer(static_cast<Byte*>(p)); }

// The buses have vtables and a deliberately non-virtual base destructor: build them in place and destroy the
// concrete type explicitly, so no deleting destructor (and no __builtin_delete) is emitted on ER5.
template <class T> static T* CreateBus() {
    void* p = AllocBlock(sizeof(T));
    return p ? new (p) T : 0;
}
template <class T> static void DestroyBus(T* p) {
    if (p) { p->~T(); FreeBlock(p); }
}

static bool NameLess(const char* a, const char* b) { return strcmp(a, b) < 0; }

unsigned Bench::listDir(const char* dir, char (*names)[kNameMax], unsigned max) {
    unsigned count = 0;
#ifdef __EPOC32__
    TFileName pattern;
    NarrowToName(dir, pattern);
    pattern.Append(_L("*.ay"));
    CDir* entries = 0;
    if (fs_.GetDir(pattern, KEntryAttNormal, ESortByName, entries) != KErrNone || !entries)
        return 0;
    for (TInt i = 0; i < entries->Count() && count < max; ++i) {
        const TDesC& n = (*entries)[i].iName;
        if (n.Length() >= kNameMax)
            continue;
        for (TInt k = 0; k < n.Length(); ++k)
            names[count][k] = char(n[k]);
        names[count][n.Length()] = 0;
        ++count;
    }
    delete entries;
#else
    DIR* d = opendir(dir);
    if (!d)
        return 0;
    while (struct dirent* e = readdir(d)) {
        size_t len = strlen(e->d_name);
        if (len < 4 || len >= kNameMax || strcasecmp(e->d_name + len - 3, ".ay") != 0 || count >= max)
            continue;
        strcpy(names[count++], e->d_name);
    }
    closedir(d);
    for (unsigned i = 1; i < count; ++i)
        for (unsigned j = i; j > 0 && NameLess(names[j], names[j - 1]); --j) {
            char tmp[kNameMax];
            strcpy(tmp, names[j]); strcpy(names[j], names[j - 1]); strcpy(names[j - 1], tmp);
        }
#endif
    return count;
}

unsigned Bench::heapFree() {
#ifdef __EPOC32__
    TInt largest = 0;
    return unsigned(User::Heap().Available(largest));
#else
    return 0;
#endif
}

unsigned Bench::number(const char* v) {
    unsigned n = 0;
    while (*v >= '0' && *v <= '9')
        n = n * 10 + unsigned(*v++ - '0');
    return n;
}

void Bench::setKey(const char* key, const char* value) {
    if (!strcmp(key, "micro")) cfg_.micro = number(value) != 0;
    else if (!strcmp(key, "ay")) cfg_.ay = number(value) != 0;
    else if (!strcmp(key, "filtered")) cfg_.filtered = number(value) != 0;
    else if (!strcmp(key, "zex")) cfg_.zex = !strcmp(value, "doc") ? 1 : !strcmp(value, "all") ? 2 : 0;
    else if (!strcmp(key, "window")) cfg_.window = number(value);
    else if (!strcmp(key, "seconds")) cfg_.seconds = number(value);
    else if (!strcmp(key, "zexsel") && strlen(value) < sizeof cfg_.zexsel) strcpy(cfg_.zexsel, value);
    else if (!strcmp(key, "maxfiles")) cfg_.maxFiles = number(value);
    else if (!strcmp(key, "corpus") && strlen(value) < sizeof cfg_.corpus) strcpy(cfg_.corpus, value);
    else if (!strcmp(key, "data") && strlen(value) < sizeof cfg_.data) strcpy(cfg_.data, value);
}

void Bench::readConfig(const char* path) {
    unsigned size = 0;
    Byte* text = readFile(path, 4096, size);
    if (!text)
        return;
    char key[24], value[100];
    unsigned i = 0;
    while (i < size) {
        unsigned k = 0, v = 0;
        while (i < size && text[i] != '=' && text[i] != '\n') { if (k < sizeof key - 1 && text[i] > ' ') key[k++] = char(text[i]); ++i; }
        if (i < size && text[i] == '=') {
            ++i;
            while (i < size && text[i] != '\n' && text[i] != '\r') { if (v < sizeof value - 1 && text[i] > ' ') value[v++] = char(text[i]); ++i; }
            key[k] = 0; value[v] = 0;
            setKey(key, value);
        }
        while (i < size && text[i] != '\n') ++i;
        ++i;
    }
    FreeBuffer(text);
}

// ---- Workloads -----------------------------------------------------------------------------------------------

void Bench::selfTest() {
    Line l;
    l.s("selftest");
    l.kv("rp", Z80RegisterPairLayoutOk() ? 1 : 0).kv("sizeof_rp", sizeof(RegisterPair)).kv("sizeof_z80", sizeof(Z80));
    l.kv("sizeof_ayplayer", sizeof(AyPlayer)).kv("sizeof_machine", sizeof(AyMachine)).kv("sizeof_int", sizeof(int));
    l.kv("heap_free", heapFree()).kv("tickhz", tickHz_);
    emit(l);
    // A tiny program with a known result: LD A,5; ADD A,A; LD B,A; INC B; JR $ -> A=10 B=11 PC=5 after 16 steps.
    BenchBus* bus = CreateBus<BenchBus>();
    Z80* cpu = bus ? new (AllocBlock(sizeof(Z80))) Z80(bus) : 0;
    unsigned pass = 0;
    if (cpu) {
        static const Byte prog[] = {0x3E, 0x05, 0x87, 0x47, 0x04, 0x18, 0xFE};
        memcpy(bus->ram, prog, sizeof prog);
        cpu->reset();
        for (int i = 0; i < 16; ++i)
            cpu->execute();
        pass = cpu->getRegA() == 10 && cpu->getRegB() == 11 && cpu->getRegPC() == 5 ? 1 : 0;
    }
    Line r;
    r.s("selftest_cpu").kv("pass", pass);
    emit(r);
    DestroyBus(cpu);
    DestroyBus(bus);
}

void Bench::micro(const char* name) {
    BenchBus* bus = CreateBus<BenchBus>();
    Z80* cpu = bus ? new (AllocBlock(sizeof(Z80))) Z80(bus) : 0;
    if (!cpu) { DestroyBus(bus); return; }
    // nop: all-zero RAM. The other loops are assembled at 0 and jump back to 0.
    static const Byte alu[] = {0x3E, 0x12, 0x80, 0x04, 0xA9, 0x4F, 0xD6, 0x03, 0xE6, 0x7F, 0x67, 0x19, 0x1B,
                               0x32, 0x00, 0x90, 0x3A, 0x00, 0x90, 0xE5, 0xC1, 0xC3, 0x00, 0x00};
    static const Byte ldir[] = {0x21, 0x00, 0x80, 0x11, 0x00, 0x90, 0x01, 0x00, 0x10, 0xED, 0xB0, 0xC3, 0x00, 0x00};
    if (!strcmp(name, "alu")) memcpy(bus->ram, alu, sizeof alu);
    else if (!strcmp(name, "ldir")) memcpy(bus->ram, ldir, sizeof ldir);
    else if (!strcmp(name, "halt")) bus->ram[0] = 0x76;
    cpu->reset();
    cpu->setRegSP(0xF000);
    const unsigned t0 = ticks(), w0 = wall();
    const unsigned limit = window_ * tickHz_;
    unsigned lo = 0, giga = 0, last = bus->t, slices = 0;
    while (ticks() - t0 < limit && giga < 4 && !stopRequested()) {
        const unsigned target = bus->t + 1000000u;
        while (int(bus->t - target) < 0)
            cpu->execute();
        lo += bus->t - last;
        last = bus->t;
        if (lo >= 1000000000u) { lo -= 1000000000u; ++giga; }
        ++slices;
    }
    const unsigned t1 = ticks(), w1 = wall();
    Line l;
    l.s("micro").ks("name", name).kv("tstates_g", giga).kv("tstates_lo", lo).kv("ticks", t1 - t0).kv("wall", w1 - w0);
    l.kv("tickhz", tickHz_).kh("pc", cpu->getRegPC()).kh("regs", unsigned(cpu->getRegAF()) << 16 | cpu->getRegHL());
    emit(l);
    DestroyBus(cpu);
    DestroyBus(bus);
}

uint8_t ZexBus::fetchOpcode(uint16_t a) {
    uint8_t op = BenchBus::fetchOpcode(a);
    if (a == 0x0005) {
        switch (cpu->getRegC()) {
        case 0: finish = true; break;
        case 2: put(char(cpu->getRegE())); break;
        case 9: {
            uint16_t p = cpu->getRegDE();
            while (ram[p] != '$') put(char(ram[p++]));
            break;
        }
        default: finish = true;
        }
    }
    if (a == 0x0000)
        finish = true;
    return op;
}

void ZexBus::put(char c) {
    if (c == '\r')
        return;
    if (c == '\n') {
        text[n] = 0;
        owner->zexLine(text, t);
        n = 0;
    } else if (n < kLineMax - 1) {
        text[n++] = c;
    }
}

void Bench::zexLine(const char* text, unsigned t) {
    Line l;
    l.s("zexline").kv("t32", t).kv("ticks", ticks() - zexStartTicks_).kv("wall", wall() - startWall_).s(" text=").s(text);
    emit(l);
}

// ZEXDOC/ZEXALL keep their test pointer table at 0x013A (zero terminated). A "zexsel" list of
// 0-based indices or ranges (e.g. 1,4,13-66) rewrites it in RAM so only those tests run.
void Bench::selectTests(Byte* ram) {
    if (!cfg_.zexsel[0])
        return;
    enum { kTable = 0x013A, kMax = 80 };
    unsigned total = 0;
    while (total < kMax && (ram[kTable + 2 * total] | ram[kTable + 2 * total + 1]))
        ++total;
    unsigned ptr[kMax];
    for (unsigned i = 0; i < total; ++i)
        ptr[i] = ram[kTable + 2 * i] | (unsigned(ram[kTable + 2 * i + 1]) << 8);
    unsigned out = 0;
    const char* p = cfg_.zexsel;
    while (*p) {
        if (*p >= '0' && *p <= '9') {
            const unsigned first = number(p);
            unsigned last = first;
            while (*p >= '0' && *p <= '9')
                ++p;
            if (*p == '-') {
                ++p;
                last = number(p);
                while (*p >= '0' && *p <= '9')
                    ++p;
            }
            for (unsigned index = first; index <= last && index < total && out < kMax; ++index) {
                ram[kTable + 2 * out] = Byte(ptr[index] & 0xFF);
                ram[kTable + 2 * out + 1] = Byte(ptr[index] >> 8);
                ++out;
            }
        } else {
            ++p;
        }
    }
    ram[kTable + 2 * out] = 0;
    ram[kTable + 2 * out + 1] = 0;
    Line l;
    l.s("zexsel").kv("tests", out).kv("of", total).ks("list", cfg_.zexsel);
    emit(l);
}

void Bench::zex(const char* file) {
    char path[160];
    if (strlen(cfg_.data) + strlen(file) >= sizeof path)
        return;
    strcpy(path, cfg_.data);
    strcat(path, file);
    unsigned size = 0;
    Byte* image = readFile(path, 60000, size);
    if (!image) {
        Line l;
        l.s("zex").ks("file", file).kv("error", 1);
        emit(l);
        return;
    }
    ZexBus* bus = CreateBus<ZexBus>();
    Z80* cpu = bus ? new (AllocBlock(sizeof(Z80))) Z80(bus) : 0;
    if (!cpu) { DestroyBus(bus); FreeBuffer(image); return; }
    memcpy(&bus->ram[0x100], image, size);
    FreeBuffer(image);
    selectTests(bus->ram);
    bus->cpu = cpu;
    bus->owner = this;
    cpu->reset();
    cpu->setRegPC(0x0100);
    bus->ram[5] = 0xC9;
    zexStartTicks_ = ticks();
    const unsigned w0 = wall();
    unsigned lo = 0, giga = 0, last = bus->t;
    while (!bus->finish && !stopRequested()) {
        const unsigned target = bus->t + 1000000u;
        while (!bus->finish && int(bus->t - target) < 0)
            cpu->execute();
        lo += bus->t - last;
        last = bus->t;
        while (lo >= 1000000000u) { lo -= 1000000000u; ++giga; }
    }
    Line l;
    l.s("zex").ks("file", file).kv("completed", bus->finish ? 1 : 0).kv("tstates_g", giga).kv("tstates_lo", lo);
    l.kv("ticks", ticks() - zexStartTicks_).kv("wall", wall() - w0).kv("tickhz", tickHz_);
    emit(l);
    DestroyBus(cpu);
    DestroyBus(bus);
}

void Bench::ayRender(const char* name, const Byte* data, unsigned size) {
    const unsigned rate = cfg_.filtered ? 16000 : 8000;
    const unsigned heapBefore = heapFree();
    void* memory = AllocBlock(sizeof(AyPlayer));
    if (!memory)
        return;
    AyPlayer* player = new (memory) AyPlayer;
    volatile int channels[4] = {0, 0, 0, 0};
    Line head;
    head.s("ay").ks("file", name).kv("size", size);
    if (!player->open(data, size, rate, channels, kAyDefaultSong)) {
        head.kv("opened", 0);
        emit(head);
        player->~AyPlayer();
        FreeBlock(memory);
        return;
    }
    AudioOutput output(player, ReadAy, cfg_.filtered, 256);
    const unsigned chunks = cfg_.seconds * 20;
    unsigned hist[6] = {0, 0, 0, 0, 0, 0};
    unsigned maxTicks = 0, hash = 2166136261u, done = 0, heapMin = heapFree();
    const unsigned t0 = ticks(), w0 = wall();
    for (; done < chunks; ++done) {
        const unsigned c0 = ticks();
        Byte encoded;
        unsigned produced = 0;
        while (produced < kChunk && output.next(encoded, 256)) {
            hash = Hash(hash, encoded);
            ++produced;
        }
        const unsigned dt = ticks() - c0;
        ++hist[dt > 5 ? 5 : dt];
        if (dt > maxTicks)
            maxTicks = dt;
        if (produced < kChunk)
            break;
        if ((done & 63) == 0) {
            const unsigned f = heapFree();
            if (f < heapMin)
                heapMin = f;
            if (stopRequested())
                break;
        }
    }
    head.kv("opened", 1).kv("chunks", done).kv("ticks", ticks() - t0).kv("wall", wall() - w0).kv("max_ticks", maxTicks);
    head.kv("h0", hist[0]).kv("h1", hist[1]).kv("h2", hist[2]).kv("h3", hist[3]).kv("h4", hist[4]).kv("h5p", hist[5]);
    head.kh("hash", hash).kv("frames", player->frames()).kv("length", player->lengthFrames()).kv("rate", rate);
    head.kv("heap_before", heapBefore).kv("heap_min", heapMin).kv("tickhz", tickHz_);
    emit(head);
    player->~AyPlayer();
    FreeBlock(memory);
    Line after;
    after.s("ay_heap").ks("file", name).kv("heap_after", heapFree());
    emit(after);
}

void Bench::aySuite() {
    // Built-in synthetic tune: always available and identical everywhere (its hash is comparable with the host run).
    Byte* synthetic = static_cast<Byte*>(AllocBlock(512));
    if (synthetic) {
        buildSynthetic(synthetic, true);
        ayRender("synthetic", synthetic, 512);
        FreeBlock(synthetic);
    }
    char (*names)[kNameMax] = static_cast<char (*)[kNameMax]>(AllocBlock(kMaxFiles * kNameMax));
    if (!names)
        return;
    const unsigned count = listDir(cfg_.corpus, names, cfg_.maxFiles < unsigned(kMaxFiles) ? cfg_.maxFiles : unsigned(kMaxFiles));
    Line l;
    l.s("corpus").ks("dir", cfg_.corpus).kv("files", count);
    emit(l);
    for (unsigned i = 0; i < count && !stopRequested(); ++i) {
        char path[160];
        if (strlen(cfg_.corpus) + strlen(names[i]) >= sizeof path)
            continue;
        strcpy(path, cfg_.corpus);
        strcat(path, names[i]);
        unsigned size = 0;
        Byte* data = readFile(path, kMaxFile, size);
        if (!data) {
            Line e;
            e.s("ay").ks("file", names[i]).kv("read_error", 1);
            emit(e);
            continue;
        }
        ayRender(names[i], data, size);
        FreeBuffer(data);
    }
    FreeBlock(names);
}

void Bench::readConfigDefault() {
#ifdef __EPOC32__
    readConfig("C:\\ayz80\\aybench.cfg");
    readConfig("C:\\ayz80\\run.cfg"); // optional override; psion device put cannot overwrite aybench.cfg
#endif
}

void Bench::run() {
    window_ = cfg_.window;
    Line l;
    l.s("aybench").kv("version", 1).kv("tickhz", tickHz_);
#ifdef __EPOC32__
    l.s(" platform=epoc32 build=").s(__DATE__).s("_").s(__TIME__);
#else
    l.s(" platform=host build=").s(__DATE__).s("_").s(__TIME__);
#endif
    emit(l);
    selfTest();
    if (cfg_.micro) {
        micro("nop");
        micro("alu");
        micro("ldir");
        micro("halt");
    }
    if (cfg_.ay)
        aySuite();
    if (cfg_.zex == 1 || cfg_.zex == 2)
        zex("zexdoc.bin");
    if (cfg_.zex == 2)
        zex("zexall.bin");
    Line e;
    e.s("end").kv("stopped", stop_ ? 1 : 0).kv("wall", wall() - startWall_).kv("heap_free", heapFree());
    emit(e);
}

#ifdef __EPOC32__
GLDEF_C TInt E32Main() {
    CTrapCleanup* cleanup = CTrapCleanup::New();
    if (!cleanup)
        return KErrNoMemory;
    Bench* bench = CreateBus<Bench>();
    if (bench && bench->open()) {
        bench->readConfigDefault();
        bench->run();
        bench->close();
    }
    DestroyBus(bench);
    delete cleanup;
    return 0;
}
#else
int main(int argc, char** argv) {
    Bench* bench = CreateBus<Bench>();
    if (!bench || !bench->open())
        return 1;
    if (argc > 1)
        bench->readConfigFile(argv[1]);
    bench->run();
    bench->close();
    DestroyBus(bench);
    return 0;
}
#endif
