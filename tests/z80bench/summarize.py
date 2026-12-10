#!/usr/bin/env python3
"""Summarise ayz80.log (device or host) and compare AY hashes with a host reference log.

usage: summarize.py DEVICE_LOG [HOST_LOG]
"""
import sys


def parse(path):
    rows = []
    for raw in open(path, errors="replace"):
        parts = raw.split()
        if not parts:
            continue
        kv = {}
        for p in parts[1:]:
            if "=" in p:
                k, v = p.split("=", 1)
                kv[k] = v
        kv['_raw'] = raw
        rows.append((parts[0], kv))
    return rows


def num(kv, k, default=0):
    try:
        return int(kv.get(k, default))
    except ValueError:
        return default


def mts(kv):
    t = (num(kv, "tstates_g") * 10**9 + num(kv, "tstates_lo")) / 1e6
    secs = num(kv, "ticks") / max(num(kv, "tickhz", 1), 1)
    return t / secs if secs else 0.0


def main():
    dev = parse(sys.argv[1])
    host = parse(sys.argv[2]) if len(sys.argv) > 2 else []
    hhash = {kv["file"]: kv.get("hash") for k, kv in host if k == "ay" and "file" in kv}
    fails = []
    print("| Check | Result | Budget | Status |\n|---|---|---|---|")
    for k, kv in dev:
        if k == "micro":
            v = mts(kv)
            ok = v >= 8 or kv["name"] in ("halt", "nop", "ldir")
            print(f"| micro {kv['name']} | {v:.2f} MT/s | alu >= 8 MT/s | {'ok' if kv['name'] != 'alu' or v >= 8 else 'FAIL'} |")
            if kv["name"] == "alu" and v < 8:
                fails.append("alu throughput")
    for k, kv in dev:
        if k == "zex":
            print(f"| zex {kv.get('file')} | completed={kv.get('completed')} {mts(kv):.2f} MT/s wall={kv.get('wall')}s | completed | {'ok' if kv.get('completed') == '1' or any(k2 == 'zexsel' for k2, _ in dev) else 'FAIL'} |")
    zl = [kv["_raw"] for k, kv in dev if k == "zexline"]
    sel = [kv for k, kv in dev if k == "zexsel"]
    ok_n = sum(1 for r in zl if " OK" in r or r.rstrip().endswith("OK"))
    err_n = sum(1 for r in zl if "ERROR" in r)
    if sel:
        want = num(sel[0], "tests")
        good = err_n == 0 and ok_n == want
        print(f"| zex subset {sel[0].get('list')} | {ok_n} of {want} OK, {err_n} ERROR | all OK | {'ok' if good else 'FAIL'} |")
        if not good:
            fails.append("zex subset")
    elif err_n:
        fails.append("zex ERROR lines")
    for k, kv in dev:
        if k != "ay" or "opened" in kv and kv["opened"] == "0":
            continue
        hz = max(num(kv, "tickhz", 1), 1)
        chunks = max(num(kv, "chunks"), 1)
        avg_ms = num(kv, "ticks") * 1000.0 / hz / chunks
        ratio = avg_ms / 50.0 * 100
        worst = num(kv, "max_ticks") * 1000.0 / hz
        heap_grow = num(kv, "heap_before") - num(kv, "heap_min")
        ref = hhash.get(kv["file"])
        hs = "n/a" if ref is None else ("match" if ref == kv.get("hash") else "MISMATCH")
        ok = ratio <= 35 and worst <= 25 + 1000.0 / hz and hs != "MISMATCH"
        if not ok:
            fails.append("ay " + kv["file"])
        print(f"| ay {kv['file']} | avg {avg_ms:.2f} ms/50 ms ({ratio:.1f}%), worst tick {worst:.0f} ms, hist {kv.get('h0')}/{kv.get('h1')}/{kv.get('h2')}/{kv.get('h3')}/{kv.get('h4')}/{kv.get('h5p')}, heap dip {heap_grow}, hash {hs} | ratio<=35%, worst<=25ms(+1 tick) | {'ok' if ok else 'FAIL'} |")
    print()
    print("FAIL: " + ", ".join(fails) if fails else "all budgets met")
    return 1 if fails else 0


sys.exit(main())
