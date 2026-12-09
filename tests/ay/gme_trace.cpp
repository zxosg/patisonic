// Driver for the patched GME (see build-gme-oracle.sh). usage: gme_trace file.ay track frames
// Prints "F n clock" (frame boundary) and "W clock reg value" lines, CPU T-states from track start.
#include <stdio.h>
#include <stdlib.h>
#include "gme/gme.h"

extern long gme_trace_frame;
int main(int argc, char** argv) {
    if (argc < 4)
        return 2;
    Music_Emu* emu = 0;
    if (gme_open_file(argv[1], &emu, 44100)) { printf("ERR open\n"); return 1; }
    if (gme_start_track(emu, atoi(argv[2]))) { printf("ERR start\n"); return 1; }
    long frames = atol(argv[3]);
    static short buf[882 * 2];
    printf("START\n");
    long idle = 0, last = -1;
    while (gme_trace_frame < frames) {
        if (gme_play(emu, 882, buf)) { printf("ERR play\n"); return 1; }
        // GME stops running the CPU when the track ends (silence/length); the frame counter then stalls.
        if (gme_trace_frame == last) { if (++idle > 2000) break; } else { idle = 0; last = gme_trace_frame; }
    }
    gme_delete(emu);
    return 0;
}
