#!/usr/bin/env python3
"""Find which CAN message bits change with driving state, from the HUD's capture export.

Usage:  python tools/analyze_capture.py segments.csv [--ids 399,1399] [--all]

segments.csv columns: seg,label,t_start_ms,id,count,one,zero
  one  = OR of every payload seen in the segment      (a bit set here was 1 at least once)
  zero = OR of every inverted payload                  (a bit set here was 0 at least once)
A bit that is in one and not in zero is constantly 1 in that segment; in zero and not in one, constantly 0; in both, it
toggled (counters, checksums, live values). State signals show up as bits that are constant inside each segment but
differ between segments. Message IDs that exist only in some segments are reported too (e.g. autopilot messages that
only appear while engaged).
"""
import argparse
import csv
import sys
from collections import defaultdict


def parse(path):
    segs = {}      # seg -> label
    data = defaultdict(dict)  # id -> seg -> (count, one:int, zero:int)
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            s = int(r["seg"])
            segs[s] = r["label"]
            data[int(r["id"], 16)][s] = (int(r["count"]), int(r["one"], 16), int(r["zero"], 16))
    return segs, data


def to_int(hexstr_le_bytes):
    return hexstr_le_bytes  # kept for clarity: values below are byte-ordered ints


def byte_mask(v):
    # one/zero are 16 hex chars = 8 bytes in payload order; payload bit n is byte n//8, bit n%8 (LSB-first CAN signals)
    return [(v >> (8 * (7 - i))) & 0xFF for i in range(8)]


def bits_of(v):
    b = byte_mask(v)
    return [(b[n // 8] >> (n % 8)) & 1 for n in range(64)]


def describe_runs(bit_positions):
    out, start, prev = [], None, None
    for p in sorted(bit_positions):
        if start is None:
            start = prev = p
        elif p == prev + 1:
            prev = p
        else:
            out.append((start, prev)); start = prev = p
    if start is not None:
        out.append((start, prev))
    return ",".join(f"{a}" if a == b else f"{a}..{b}" for a, b in out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("csv")
    ap.add_argument("--ids", help="comma separated hex IDs to always show in detail")
    ap.add_argument("--all", action="store_true", help="also list IDs with no differing constant bits")
    a = ap.parse_args()
    segs, data = parse(a.csv)
    labels = [segs[s] for s in sorted(segs)]
    print("segments:", ", ".join(f"{s}:{segs[s]}" for s in sorted(segs)))
    focus = {int(x, 16) for x in a.ids.split(",")} if a.ids else set()
    nseg = len(segs)

    rows = []
    for mid, per in sorted(data.items()):
        present = sorted(per)
        const = {}  # seg -> {bit: value}
        for s in present:
            cnt, one, zero = per[s]
            o, z = bits_of(one), bits_of(zero)
            const[s] = {n: o[n] for n in range(64) if not (o[n] and z[n])}
        # bits constant in at least two segments whose value is not the same everywhere
        diff = []
        for n in range(64):
            vals = {s: const[s][n] for s in present if n in const[s]}
            if len(vals) >= 2 and len(set(vals.values())) > 1:
                diff.append((n, vals))
        only = len(present) < nseg
        rows.append((mid, present, diff, only))

    print("\n== IDs present only in some segments (appear/disappear with state) ==")
    for mid, present, diff, only in rows:
        if only and len(present) >= 1:
            print(f"  {mid:04X}: in {[segs[s] for s in present]}")

    print("\n== IDs with bits that are constant within segments but differ between them ==")
    for mid, present, diff, only in sorted(rows, key=lambda r: -len(r[2])):
        if not diff and mid not in focus:
            continue
        # keep it readable: group by identical per-segment value pattern
        print(f"  {mid:04X}: {len(diff)} differing bit(s): bit(s) {describe_runs([n for n, _ in diff])}")
        shown = 0
        for n, vals in diff:
            if shown >= 12:
                print("        ...")
                break
            print("        bit %2d: " % n + "  ".join(f"{segs[s]}[{s}]={v}" for s, v in sorted(vals.items())))
            shown += 1
    if a.all:
        print("\n== IDs with no differing constant bits ==")
        print("  " + " ".join(f"{m:04X}" for m, _, d, _ in rows if not d))


if __name__ == "__main__":
    main()
