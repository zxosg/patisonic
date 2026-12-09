// ay_trace file.ay [song] [frames] : prints "F n clock" at each frame interrupt and "W clock reg value" per AY write.
// Same format as the GME oracle (gme_trace); clocks are CPU T-states from song start.
#include <stdio.h>
#include <stdlib.h>
#include "ay_machine.h"

static AyMachine machine; // 64 KB, keep off the stack

int main(int argc, char** argv) {
    if (argc < 2)
        return 2;
    FILE* f = fopen(argv[1], "rb");
    if (!f)
        return 2;
    static Byte data[kAyMaxFileSize + 1];
    Word size = static_cast<Word>(fread(data, 1, sizeof data, f));
    fclose(f);
    AyFile file;
    if (file.open(data, size) != kAyOk) {
        printf("ERR open\n");
        return 1;
    }
    Word song = argc > 2 ? static_cast<Word>(atoi(argv[2])) : file.firstSong();
    Word frames = argc > 3 ? static_cast<Word>(atoi(argv[3])) : 500;
    Word warnings = 0;
    if (machine.load(file, song, &warnings) != kAyOk) {
        printf("ERR load\n");
        return 1;
    }
    printf("START\n");
    Word printed = 0;
    while (machine.frames() < frames) {
        machine.runUntil(machine.clock() + 1);
        AyWrite w;
        while (machine.popWrite(w))
            printf("W %u %u %u\n", static_cast<unsigned>(w.clock), w.reg, w.value);
        while (printed < machine.frames()) {
            ++printed;
            printf("F %u %u\n", printed, static_cast<unsigned>(machine.frameStartClock()));
        }
    }
    printf("MODE %s\n", machine.cpcMode() ? "cpc" : (machine.spectrumMode() ? "spectrum" : "none"));
    return 0;
}
