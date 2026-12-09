#!/usr/bin/env python3
"""Compare ay_trace and gme_trace outputs for one file.
Per frame the ordered (reg, value) write sequence must be identical (error); per-write offset from the frame start
may differ (reported as deviation statistics). usage: compare.py trace_a trace_b [frames]"""
import sys

def parse(path, limit):
    frames = {}
    cur = 0
    starts = {0: 0}
    for line in open(path):
        p = line.split()
        if not p or (p[0] == 'W' and len(p) != 4) or (p[0] == 'F' and len(p) != 3):
            continue
        if p[0] == 'F':
            cur = int(p[1])
            starts[cur] = int(p[2])
            if cur > limit:
                break
        elif p[0] == 'W':
            frames.setdefault(cur, []).append((int(p[2]), int(p[3]), int(p[1]) - starts[cur]))
        elif p[0] == 'ERR':
            return None
    return frames, starts

def main():
    limit = int(sys.argv[3]) if len(sys.argv) > 3 else 10**9
    a, b = parse(sys.argv[1], limit), parse(sys.argv[2], limit)
    if a is None or b is None:
        print('ERROR load'); return 3
    (fa, sa), (fb, sb) = a, b
    last = min(max(sa), max(sb), limit) - 1  # last fully recorded frame
    bad = None
    maxdev = 0
    for fr in range(0, last + 1):
        xa, xb = fa.get(fr, []), fb.get(fr, [])
        if [(r, v) for r, v, _ in xa] != [(r, v) for r, v, _ in xb]:
            bad = fr
            break
        for (_, _, ta), (_, _, tb) in zip(xa, xb):
            maxdev = max(maxdev, abs(ta - tb))
    if bad is None:
        print('MATCH frames=%d maxdev=%d' % (last + 1, maxdev))
        return 0
    print('DIFF frame=%d a=%s b=%s' % (bad, fa.get(bad, [])[:6], fb.get(bad, [])[:6]))
    return 1

sys.exit(main())
