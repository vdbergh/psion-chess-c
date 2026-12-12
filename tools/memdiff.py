#!/usr/bin/env python3
"""Compare two data segment images (snapshots from validation/reference.patch,
or extracted/data.bin, which is padded with zeros to 64 KB): print the
differing ranges and the registers of snapshots."""
import struct
import sys


def load(path):
    d = open(path, "rb").read()
    regs = struct.unpack("<13H", d[65536:65536 + 26]) if len(d) >= 65562 else None
    return (d[:65536] + bytes(65536))[:65536], regs


def ranges(a, b, gap=4):
    """Differing ranges; differences less than gap bytes apart are merged."""
    diff = [i for i in range(65536) if a[i] != b[i]]
    out = []
    for i in diff:
        if out and i - out[-1][1] <= gap:
            out[-1][1] = i
        else:
            out.append([i, i])
    return out


def main():
    (a, ra), (b, rb) = load(sys.argv[1]), load(sys.argv[2])
    names = "ax bx cx dx si di bp sp ds es ss flags".split()
    for r, n in ((ra, sys.argv[1]), (rb, sys.argv[2])):
        if r:
            print(n.split("/")[-1] + ":", " ".join(f"{k}={v:04X}" for k, v in zip(names, r)))
    total = 0
    for lo, hi in ranges(a, b):
        total += hi - lo + 1
        sa = a[lo:hi + 1].hex() if hi - lo < 16 else a[lo:lo + 16].hex() + "..."
        sb = b[lo:hi + 1].hex() if hi - lo < 16 else b[lo:lo + 16].hex() + "..."
        print(f"{lo:04X}..{hi:04X} ({hi - lo + 1:5}) {sa} -> {sb}")
    print(total, "bytes differ")


if __name__ == "__main__":
    main()
