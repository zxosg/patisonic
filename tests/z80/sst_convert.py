#!/usr/bin/env python3
"""Convert SingleStepTests/z80 v1 JSON (MIT, https://github.com/SingleStepTests/z80) to the line format read by sst.cpp.

usage: sst_convert.py <v1 dir> <out dir>

One output line per test:
  name_without_spaces  I <initial regs, 23 values + q> <nram> (addr val)* <nports> (addr val)*
                       F <final regs, 23 values> <nram> (addr val)*
                       C <total T> <nevents> (kind addr val startT)*
Register order: pc sp a b c d e f h l i r ei wz ix iy af_ bc_ de_ hl_ im iff1 iff2 (+ q for the initial state: non-zero means the previous instruction modified F).
Event kinds: 0 mem read, 1 mem write, 2 port read, 3 port write; startT is the T-state index at which the
machine cycle begins (mem: one T before MREQ is asserted, port: two T before IORQ); val -1 = unknown.
"""
import json, os, sys
from multiprocessing import Pool

REGS = "pc sp a b c d e f h l i r ei wz ix iy af_ bc_ de_ hl_ im iff1 iff2".split()


def conv(args):
    src, dst = args
    tests = json.load(open(src))
    out = []
    for t in tests:
        ini, fin = t["initial"], t["final"]
        cyc = t["cycles"]
        ev = []
        for i, (addr, data, pins) in enumerate(cyc):
            mem = pins[2] == "m"
            io = pins[3] == "i"
            if not (mem or io):
                continue
            rd = pins[0] == "r"
            if mem:
                kind = 0 if rd else 1
                start = i - 1
            else:
                kind = 2 if rd else 3
                start = i - 2
            if rd:
                val = cyc[i + 1][1] if i + 1 < len(cyc) and cyc[i + 1][1] is not None else -1
            else:
                val = data if data is not None else -1
            ev.append((kind, addr, val, start))
        # a port cycle can show IORQ on more than one T (wait states); keep the first of each run
        dedup = []
        for e in ev:
            if dedup and dedup[-1][0] == e[0] and dedup[-1][1] == e[1] and e[3] - dedup[-1][3] == 1 and e[0] >= 2:
                continue
            dedup.append(e)
        ev = dedup
        parts = [t["name"].replace(" ", "_"), "I"]
        parts += [str(ini[r]) for r in REGS + ["q"]]
        parts.append(str(len(ini["ram"])))
        for a, v in ini["ram"]:
            parts += [str(a), str(v)]
        ports = t.get("ports", [])
        parts.append(str(len(ports)))
        for a, v, d in ports:
            parts += [str(a), str(v)]
        parts.append("F")
        parts += [str(fin[r]) for r in REGS]
        parts.append(str(len(fin["ram"])))
        for a, v in fin["ram"]:
            parts += [str(a), str(v)]
        parts += ["C", str(len(cyc)), str(len(ev))]
        for e in ev:
            parts += [str(x) for x in e]
        out.append(" ".join(parts))
    with open(dst, "w") as f:
        f.write("\n".join(out) + "\n")
    return len(out)


if __name__ == "__main__":
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    jobs = [(os.path.join(src, n), os.path.join(dst, n[:-5].replace(" ", "_") + ".txt"))
            for n in sorted(os.listdir(src)) if n.endswith(".json")]
    with Pool() as p:
        total = sum(p.map(conv, jobs))
    print("converted %d files, %d tests" % (len(jobs), total))
