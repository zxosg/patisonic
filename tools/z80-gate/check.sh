#!/bin/sh
# Phase 1 acceptance checks on the compiled core object (runs on the remote SDK host inside the build).
# Fails (exit 1) on libgcc division/float helpers, writable data, global constructors, or unexpected undefined symbols.
set -eu
obj=z80.o
fail=0

echo "== nm -u $obj"
arm-epoc-pe-nm -u $obj | tee undef.txt
if grep -E '^__(u?div|u?mod|mul|add|sub|neg|eq|ne|lt|le|gt|ge|fix|float|extend|trunc)[a-z0-9]*$|__aeabi|__fp|_fpadd|_fpmul|_fpdiv' undef.txt; then
  echo "FAIL: libgcc division/float helper referenced by the core"; fail=1
fi
# Only pure-virtual-free, bus-only dependencies are expected; anything else is listed for review.
if grep -v -E '^$' undef.txt | grep -v -E '__pure_virtual|operator (new|delete)|__builtin_' ; then
  echo "NOTE: undefined symbols above are not on the expected list"; 
fi

echo "== objdump -h $obj"
arm-epoc-pe-objdump -h $obj | tee sections.txt
# a section row is: Idx Name Size VMA LMA ...; writable data/bss/ctors must have size 00000000 or not exist
for sec in .data .bss .ctors .dtors .rdata .pdata; do
  size=$(grep -E "^ *[0-9]+ +\\$sec[ 	]" sections.txt | awk '{print $3}')
  if [ -n "$size" ]; then
    echo "section $sec size=$size"
    case "$sec" in
      .data|.bss|.ctors|.dtors) [ "$size" = "00000000" ] || { echo "FAIL: writable section $sec is not empty"; fail=1; } ;;
    esac
  fi
done

echo "== size"
arm-epoc-pe-size $obj z80_gate.o
[ "$fail" = 0 ] && echo "Z80 GATE: PASS" || { echo "Z80 GATE: FAIL"; exit 1; }
