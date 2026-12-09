#!/usr/bin/env bash
# Run in a shell configured for the ER5 SDK.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
output=${1:-patisonic-build.tar}
tar -C "$root" -cf - src epoc assets/icons tools/make-aif.py third_party/z80cpp/z80.cpp third_party/z80cpp/z80.h third_party/z80cpp/z80_types.h third_party/z80cpp/z80operations.h |
    sh "$root/tools/build-remote.sh" > "$output"
