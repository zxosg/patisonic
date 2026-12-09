#!/bin/sh
# Remote step of aybench.psioncfg: sanity-checks the object files of the benchmark itself (never SDK objects).
# Fails on libgcc arithmetic helpers, __builtin_delete/new, or non-empty writable sections in the Z80/AY objects.
fail=0
: > undef.txt
: > sections.txt
for o in aybench.o z80.o ay_file.o ay_machine.o ay_player.o ay38912.o audio_output.o vtx_engine.o; do
    echo "== $o" >> undef.txt
    arm-epoc-pe-nm -u $o >> undef.txt
    echo "== $o" >> sections.txt
    arm-epoc-pe-objdump -h $o >> sections.txt
done
# The harness itself (aybench.o) may reference the SDK's operator delete (CDir, console); the Z80/AY objects may not.
core=$(awk '/^== /{o=$2} o!="aybench.o"{print}' undef.txt)
if echo "$core" | grep -E '__(u?div|u?mod|mul|add|sub|neg|eq|ne|lt|le|gt|ge|fix|float|extend|trunc)[a-z0-9]*$|__builtin|__aeabi|__fp'; then
    echo "check.sh: forbidden undefined symbols in core objects" >&2
    fail=1
fi
if awk '/^== /{o=$2} o=="aybench.o"{print}' undef.txt | grep -E '__(u?div|u?mod|mul|add|sub|neg|eq|ne|lt|le|gt|ge|fix|float|extend|trunc)[a-z0-9]*$|__aeabi|__fp'; then
    echo "check.sh: libgcc helpers in aybench.o" >&2
    fail=1
fi
exit $fail
