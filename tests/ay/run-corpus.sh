#!/bin/sh
# usage: run-corpus.sh corpus_dir ay_trace gme_trace [frames]  -> one line per file (first song only), summary at end
D=$1; A=$2; G=$3; N=${4:-500}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
m=0; d=0; e=0
for f in "$D"/*.ay; do
  timeout 60 "$A" "$f" 0 "$N" > "$T/a" 2>/dev/null; timeout 60 "$G" "$f" 0 "$N" > "$T/g" 2>/dev/null
  r=$(python3 "$(dirname "$0")/compare.py" "$T/a" "$T/g" "$N" 2>&1 | head -1)
  echo "$(basename "$f") $r"
done
