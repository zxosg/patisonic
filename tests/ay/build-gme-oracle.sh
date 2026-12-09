#!/bin/sh
# Builds a GME-based AY write tracer in a temporary directory. GME is LGPL and is NOT vendored: point GME_DIR at a
# checkout (https://github.com/libgme/game-music-emu). The checkout is copied, patched and built outside the repo.
# usage: GME_DIR=/path/to/gme tests/ay/build-gme-oracle.sh [out-binary]
set -e
: "${GME_DIR:?set GME_DIR to a game-music-emu checkout}"
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-/tmp/ay-oracle/gme_trace}
WORK=$(mktemp -d /tmp/gme-oracle.XXXXXX)
trap 'rm -rf "$WORK"' EXIT
cp -r "$GME_DIR" "$WORK/gme"
python3 - "$WORK/gme/gme/Ay_Emu.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
def sub(old, new):
    global s
    assert s.count(old) == 1, old
    s = s.replace(old, new)
sub('#include "blargg_source.h"',
    '#include "blargg_source.h"\n#include <stdio.h>\nlong gme_trace_base = 0; long gme_trace_frame = 0;')
sub('\t\t\tnext_play += play_period;\n',
    '\t\t\tprintf("F %ld %ld\\n", ++gme_trace_frame, gme_trace_base + (long) next_play);\n'
    '\t\t\tnext_play += play_period;\n')
sub('\tduration = time();\n\tnext_play -= duration;',
    '\tduration = time();\n\tgme_trace_base += duration;\n\tnext_play -= duration;')
s = s.replace('apu.write( time, apu_addr, data );',
              'printf("W %ld %d %d\\n", gme_trace_base + (long) time, apu_addr, data); apu.write( time, apu_addr, data );')
s = s.replace('apu.write( time, apu_addr, cpc_latch );',
              'printf("W %ld %d %d\\n", gme_trace_base + (long) time, apu_addr, cpc_latch); apu.write( time, apu_addr, cpc_latch );')
open(p, 'w').write(s)
PY
cmake -S "$WORK/gme" -B "$WORK/b" -DCMAKE_BUILD_TYPE=Release -DGME_BUILD_SHARED=OFF -DGME_BUILD_STATIC=ON \
  -DGME_BUILD_EXAMPLES=OFF -DGME_BUILD_TESTING=OFF -DGME_ZLIB=OFF \
  -DUSE_GME_GBS=OFF -DUSE_GME_GYM=OFF -DUSE_GME_HES=OFF -DUSE_GME_KSS=OFF -DUSE_GME_NSF=OFF -DUSE_GME_NSFE=OFF \
  -DUSE_GME_SAP=OFF -DUSE_GME_SP2=OFF -DUSE_GME_SPC=OFF -DUSE_GME_VGM=OFF >/dev/null
cmake --build "$WORK/b" -j4 >/dev/null
mkdir -p "$(dirname "$OUT")"
LIB=$(find "$WORK/b" -name 'libgme*.a' | head -1)
g++ -O2 -I"$WORK/gme" "$HERE/gme_trace.cpp" "$LIB" -o "$OUT"
echo "built $OUT"
