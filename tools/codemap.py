#!/usr/bin/env python3
"""Map the code of Chess2.ovl's segment 0259 by recursive traversal.

Starts at 0000 (where the overlay loader jumps), follows jumps, branches
and calls, and reports the routines (call targets), the instructions
reached, and the indirect jumps and calls that could not be followed.

With --cov FILE (a coverage file from validation/coverage.patch: IP,
executions, executions while Psion thinks), every executed address below
the overlay area that the traversal does not reach becomes another entry
point (these are the targets of indirect jumps and calls), and the
routine table (--table) gets the execution counts.

Regions (offsets in segment 0259):
  0000..0367  start-up, interrupt handlers, runtime support
  0368..350F  Lang's engine (hand-written assembly)
  3510..361A  stubs: the engine's calls into Psion's compiled code
  361B..43C9  Lang's engine (continued: board setup, book, ...)
  43CA..73CF  Psion's compiled code (C) and its runtime library
  73D0..74BF  the segment table (segment 07CE), not code
  74C0..      overlay area: other code is loaded here at run time
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import x86  # noqa: E402

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = (0x73D0, 0x74C0)  # the segment table (segment 07CE), not code


def load():
    return open(os.path.join(root, "extracted", "code.bin"), "rb").read()


def trace(code, entries, routines=None):
    insns = {}          # addr -> Insn
    owner = {}          # addr -> routine that first reached it
    routines = dict(routines or {})   # entry -> set of callers
    indirect = []       # (addr, insn)
    far = []
    problems = []
    work = [(e, e) for e in entries]
    for e in entries:
        routines.setdefault(e, set())
    while work:
        a, r = work.pop()
        while True:
            if a in insns:
                break
            if TABLE[0] <= a < TABLE[1] or a >= len(code):
                problems.append((a, r, "not code"))
                break
            try:
                ins = x86.decode(code, a)
            except x86.DecodeError as ex:
                problems.append((a, r, str(ex)))
                break
            insns[a] = ins
            owner[a] = r
            kind, tgt = x86.flow(ins)
            if kind == "seq":
                a = ins.next
                continue
            if kind == "jmp":
                if tgt is None:
                    indirect.append(ins)
                    break
                a = tgt
                continue
            if kind == "jcc":
                work.append((tgt, r))
                a = ins.next
                continue
            if kind == "call":
                if tgt is None:
                    indirect.append(ins)
                else:
                    routines.setdefault(tgt, set()).add(a)
                    work.append((tgt, tgt))
                a = ins.next
                continue
            if kind == "callfar":
                far.append(ins)
                a = ins.next
                continue
            if kind == "ret":
                break
            far.append(ins)
            break
    return insns, owner, routines, indirect, far, problems


OVERLAY = 0x74C0
REGIONS = [(0x0000, "startup"), (0x0368, "engine"), (0x3510, "stubs"),
           (0x361B, "engine"), (0x43CA, "psion-c"), (0x73D0, "table"),
           (0x74C0, "overlay")]


def region(a):
    name = REGIONS[0][1]
    for start, n in REGIONS:
        if a >= start:
            name = n
    return name


def load_cov(path):
    cov = {}
    for line in open(path):
        a, n, t = line.split()
        cov[int(a, 16)] = (int(n), int(t))
    return cov


def trace_with_cov(code, cov):
    """Trace from 0000, adding unreached executed addresses as entries
    (lowest first) until all executed code below the overlay area is
    reached. Returns the trace and the added entries."""
    seeds = [0]
    while True:
        result = trace(code, seeds)
        missing = [a for a in cov if a not in result[0] and a < OVERLAY]
        if not missing:
            return result, seeds[1:]
        seeds.append(min(missing))


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--cov")
    ap.add_argument("--table", action="store_true",
                    help="print the routine table")
    ap.add_argument("entries", nargs="*")
    args = ap.parse_args()
    code = load()
    cov = load_cov(args.cov) if args.cov else {}
    if args.entries:
        result = trace(code, [int(x, 16) for x in args.entries])
        seeds = []
    elif cov:
        result, seeds = trace_with_cov(code, cov)
    else:
        result, seeds = trace(code, [0]), []
    insns, owner, routines, indirect, far, problems = result
    for e in seeds:
        routines.setdefault(e, set())
    if args.table:
        # Per routine: region, instructions owned, executions (all and
        # while thinking) of its instructions, callers.
        own = {}
        for a, r in owner.items():
            own.setdefault(r, []).append(a)
        print("entry region   insns   executed    thinking  how reached / callers")
        for r in sorted(routines):
            addrs = own.get(r, [])
            n = sum(cov.get(a, (0, 0))[0] for a in addrs)
            t = sum(cov.get(a, (0, 0))[1] for a in addrs)
            how = "indirect" if r in seeds else " ".join(
                f"{c:04X}" for c in sorted(routines[r])[:6])
            print(f"{r:04X}  {region(r):8} {len(addrs):5} {n:10} {t:11}  {how}")
        return
    print(f"{len(insns)} instructions, {sum(i.length for i in insns.values())}"
          f" bytes, {len(routines)} routines, {len(seeds)} entries from"
          f" coverage")
    print("indirect:")
    for i in sorted(indirect, key=lambda i: i.addr):
        print(f"  {i.addr:04X} {i.text()}   (in {owner[i.addr]:04X})")
    print("far:")
    for i in sorted(far, key=lambda i: i.addr):
        print(f"  {i.addr:04X} {i.text()}")
    print("problems:")
    for a, r, msg in problems:
        print(f"  {a:04X} (from {r:04X}) {msg}")


if __name__ == "__main__":
    main()
