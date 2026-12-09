// SingleStepTests/z80 runner (data converted by sst_convert.py). Usage: sst <txt dir> [name-prefix]
// Per test: load state, run one instruction, compare registers, RAM, total T-states and the ordered bus events
// (kind, address, value, clock at callback entry) against the reference trace.
#include <dirent.h>
#include <stdlib.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include "testbus.h"

struct Ev { int kind; long addr, val, start; };

static int failures = 0, tests = 0, shown = 0;
static unsigned long statFail[8];

static void fail(const std::string &file, const std::string &name, const char *what, long a, long b) {
    failures++;
    if (shown < 40) {
        shown++;
        printf("FAIL %s %s: %s got %ld expected %ld\n", file.c_str(), name.c_str(), what, a, b);
    }
}

static bool runFile(const std::string &dir, const std::string &fname, TestBus &bus, Z80 &cpu) {
    std::ifstream f((dir + "/" + fname).c_str());
    std::string line;
    int fileFailsBefore = failures;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        std::string name, tag;
        long ir[24], fr[23];
        in >> name >> tag;
        for (int i = 0; i < 24; i++) in >> ir[i];
        bus.clear();
        bus.recording = true;
        long n; in >> n;
        for (long i = 0; i < n; i++) { long a, v; in >> a >> v; bus.ram[a & 0xffff] = (uint8_t)v; }
        in >> n;
        for (long i = 0; i < n; i++) { long a, v; in >> a >> v; bus.ports[a & 0xffff] = (uint8_t)v; }
        in >> tag;
        for (int i = 0; i < 23; i++) in >> fr[i];
        std::vector<std::pair<long, long> > fram;
        in >> n;
        for (long i = 0; i < n; i++) { long a, v; in >> a >> v; fram.push_back(std::make_pair(a, v)); }
        long nT, nev; in >> tag >> nT >> nev;
        std::vector<Ev> ev(nev);
        for (long i = 0; i < nev; i++) in >> ev[i].kind >> ev[i].addr >> ev[i].val >> ev[i].start;

        cpu.reset();
        cpu.setRegPC(ir[0]); cpu.setRegSP(ir[1]); cpu.setRegA(ir[2]); cpu.setRegB(ir[3]); cpu.setRegC(ir[4]);
        cpu.setRegD(ir[5]); cpu.setRegE(ir[6]); cpu.setFlags(ir[7]); cpu.setRegH(ir[8]); cpu.setRegL(ir[9]);
        cpu.setRegI(ir[10]); cpu.setRegR(ir[11]); cpu.setPendingEI(ir[12] != 0); cpu.setMemPtr(ir[13]);
        cpu.setRegIX(ir[14]); cpu.setRegIY(ir[15]); cpu.setRegAFx(ir[16]); cpu.setRegBCx(ir[17]);
        cpu.setRegDEx(ir[18]); cpu.setRegHLx(ir[19]);
        cpu.setIM(static_cast<Z80::IntMode>(ir[20])); cpu.setIFF1(ir[21] != 0); cpu.setIFF2(ir[22] != 0);
        cpu.lastFlagQ = ir[23] != 0; // Q != 0: previous instruction changed F (SCF/CCF bits 3/5 depend on it)

        stepInstruction(cpu);
        tests++;
        int before = failures;
        const char *nm = name.c_str();
        long got[23] = { cpu.getRegPC(), cpu.getRegSP(), cpu.getRegA(), cpu.getRegB(), cpu.getRegC(), cpu.getRegD(),
            cpu.getRegE(), cpu.getFlags(), cpu.getRegH(), cpu.getRegL(), cpu.getRegI(), cpu.getRegR(),
            cpu.isPendingEI() ? 1 : 0, cpu.getMemPtr(), cpu.getRegIX(), cpu.getRegIY(), cpu.getRegAFx(),
            cpu.getRegBCx(), cpu.getRegDEx(), cpu.getRegHLx(), (long)cpu.getIM(), cpu.isIFF1() ? 1 : 0,
            cpu.isIFF2() ? 1 : 0 };
        static const char *rn[23] = { "pc", "sp", "a", "b", "c", "d", "e", "f", "h", "l", "i", "r", "ei", "wz",
            "ix", "iy", "af'", "bc'", "de'", "hl'", "im", "iff1", "iff2" };
        for (int i = 0; i < 23; i++)
            if (got[i] != fr[i]) { fail(fname, name, rn[i], got[i], fr[i]); statFail[0]++; break; }
        for (size_t i = 0; i < fram.size(); i++)
            if (bus.ram[fram[i].first & 0xffff] != fram[i].second) {
                fail(fname, name, "ram", bus.ram[fram[i].first & 0xffff], fram[i].second); statFail[1]++; break; }
        if ((long)bus.tstates != nT) { fail(fname, name, "T-states", (long)bus.tstates, nT); statFail[2]++; }
        // bus events: only data-bearing cycles are compared (idle cycles are covered by T-state total + start clock)
        std::vector<Event> got_ev;
        for (size_t i = 0; i < bus.log.size(); i++) {
            int k = bus.log[i].kind;
            if (k == EV_FETCH || k == EV_RD || k == EV_WR || k == EV_IN || k == EV_OUT) got_ev.push_back(bus.log[i]);
        }
        if ((long)got_ev.size() != nev) { fail(fname, name, "event count", (long)got_ev.size(), nev); statFail[3]++; }
        else for (long i = 0; i < nev; i++) {
            const Event &g = got_ev[i];
            int gk = (g.kind == EV_FETCH || g.kind == EV_RD) ? 0 : g.kind == EV_WR ? 1 : g.kind == EV_IN ? 2 : 3;
            if (gk != ev[i].kind || g.addr != ev[i].addr) {
                fail(fname, name, "event kind/addr", g.addr, ev[i].addr); statFail[4]++; break; }
            if (ev[i].val >= 0 && g.val != ev[i].val) {
                fail(fname, name, "event value", g.val, ev[i].val); statFail[5]++; break; }
            if ((long)g.clock != ev[i].start) {
                fail(fname, name, "event start clock", (long)g.clock, ev[i].start); statFail[6]++; break; }
        }
        (void)before; (void)nm;
    }
    return failures == fileFailsBefore;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: sst <txt dir> [prefix]\n"); return 2; }
    std::string dir = argv[1], prefix = argc > 2 ? argv[2] : "";
    std::vector<std::string> files;
    DIR *d = opendir(dir.c_str());
    if (!d) { fprintf(stderr, "cannot open %s\n", dir.c_str()); return 2; }
    for (struct dirent *e; (e = readdir(d)) != 0;) {
        std::string n = e->d_name;
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".txt") == 0 && n.compare(0, prefix.size(), prefix) == 0)
            files.push_back(n);
    }
    closedir(d);
    std::sort(files.begin(), files.end());
    TestBus *bus = new TestBus;
    Z80 *cpu = new Z80(bus);
    int badFiles = 0;
    for (size_t i = 0; i < files.size(); i++)
        if (!runFile(dir, files[i], *bus, *cpu)) badFiles++;
    printf("SST files=%d tests=%d failures=%d files_with_failures=%d\n", (int)files.size(), tests, failures, badFiles);
    printf("SST by class: state=%lu ram=%lu tstates=%lu evcount=%lu evaddr=%lu evval=%lu evclock=%lu\n",
           statFail[0], statFail[1], statFail[2], statFail[3], statFail[4], statFail[5], statFail[6]);
    delete cpu; delete bus;
    return failures ? 1 : 0;
}
