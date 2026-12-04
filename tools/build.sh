#!/usr/bin/env bash
# Run in a shell configured for the ER5 SDK.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
output=${1:-patisonic-build.tar}
tar -C "$root" -cf - src epoc tools/make-aif.py tools/make-icons.py |
    sh "$root/tools/build-remote.sh" > "$output"
