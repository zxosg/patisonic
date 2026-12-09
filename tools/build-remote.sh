#!/bin/sh
# Reads a tar stream of the project sources and writes the built files as a tar stream.
set -eu
d=$(mktemp -d)
trap 'rm -rf -- "$d"' EXIT
cd "$d"
tar -xf -
cp third_party/z80cpp/z80.cpp third_party/z80cpp/*.h src/
cp epoc/* tools/make-aif.py assets/icons/*.bmp src/
cd src
export WINEPREFIX="$d/wine" WINEDEBUG=-all
include="$EPOCROOT/epoc32/include"
lib="$EPOCROOT/epoc32/release/marm/rel"

{
set -x
arm-epoc-pe-cpp -I "$include" -I . netbook.rss > netbook.rpp
sed -i '/^# [0-9]/d' netbook.rpp
wine "$EPOCROOT/epoc32/tools/rcomp.exe" -oPatiSonic.rsc -hnetbook.rsg -inetbook.rss -snetbook.rpp
for unit in ay38912 z80 ay_file ay_machine ay_player lh5 vtx_engine ym pt3 pt3_tables mod sqt stc audio_output playback app recognizer; do
  arm-epoc-pe-g++ -c -nostdinc -I "$include" -march=armv4t     -mapcs-32 -mshort-load-bytes -msoft-float -O2 -fno-builtin -fcheck-new -fvtable-thunks     -D__SYMBIAN32__ -D__PSISOFT32__ -D__GCC32__ -D__EPOC32__ -D__MARM__     -D__DLL__ -DNDEBUG "$unit.cpp" -o "$unit.o"
done
set -- "$lib/edll.o" app.o playback.o vtx_engine.o ay38912.o z80.o ay_file.o ay_machine.o ay_player.o lh5.o ym.o pt3.o   pt3_tables.o mod.o sqt.o stc.o audio_output.o "$lib/eikon.lib" "$lib/apparc.lib"   "$lib/cone.lib" "$lib/ws32.lib" "$lib/gdi.lib" "$lib/fbscli.lib" "$lib/efsrv.lib" "$lib/euser.lib"
arm-epoc-pe-ld -s --dll -e _E32Dll --base-file netbook.bas -o netbook.pe "$@"
arm-epoc-pe-dlltool --as=arm-epoc-pe-as --def netbook.def --dllname 'PatiSonic[0f4e4250].app'   --output-exp netbook.exp --base-file netbook.bas "$@"
arm-epoc-pe-ld -s --dll -e _E32Dll -o netbook.pe netbook.exp "$@"
arm-epoc-pe-objdump -p netbook.pe | sed -n '/Ordinal Base/,+13p'
petran netbook.pe PatiSonic.app -nocall -uid1 0x10000079 -uid2 0x1000006c -uid3 0x0f4e4250
set -- "$lib/edll.o" recognizer.o "$lib/apparc.lib" "$lib/euser.lib"
arm-epoc-pe-ld -s --dll -e _E32Dll --base-file patisonic.bas -o patisonic.pe "$@"
arm-epoc-pe-dlltool --as=arm-epoc-pe-as --def recognizer.def --dllname 'patisonic[0f4e4251].rdl' --output-exp patisonic.exp --base-file patisonic.bas "$@"
arm-epoc-pe-ld -s --dll -e _E32Dll -o patisonic.pe patisonic.exp "$@"
petran patisonic.pe patisonic.rdl -nocall -uid1 0x10000079 -uid2 0x1000013e -uid3 0x0f4e4251
wine "$EPOCROOT/epoc32/tools/bmconv.exe" aif.mbm /c8icon9.bmp /1mask9.bmp /c8icon12.bmp /1mask12.bmp /c8icon24.bmp /1mask24.bmp /c8icon32.bmp /1mask32.bmp /c8icon48.bmp /1mask48.bmp
python3 make-aif.py
wine "$EPOCROOT/epoc32/tools/makesis.exe" netbook.pkg netbook-music.sis
wineserver -w
for file in PatiSonic.app PatiSonic.rsc PatiSonic.aif patisonic.rdl netbook-music.sis; do test -s "$file"; done
} >&2
tar -cf - PatiSonic.app PatiSonic.rsc PatiSonic.aif patisonic.rdl netbook-music.sis
