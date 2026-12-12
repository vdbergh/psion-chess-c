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


def load_data():
    return open(os.path.join(root, "extracted", "data.bin"), "rb").read()


def table_seeds(code, data, insns):
    """Entry points from the engine's tables of code addresses and from
    code addresses loaded as immediates, that the traversal does not
    follow (they are reached by indirect jumps and calls):

      073E  the piece-type table: per piece code & B8, 8 bytes, of which
            words 0, 2, 4 are handlers (copied to 6700/6720/6760 by the
            board setup at 3483)
      03F0..047F  the routines of the per-ply table (copied to 5A94 by
            195B), and each entry + 3 (called at 155B)
      0682, 06BF  the key tables: 3-byte entries, key then handler
      mov r16,imm in the engine, with a value in the engine's code

    A candidate is taken only if it does not fall inside an instruction
    already found (most immediates are data addresses)."""
    def word(a):
        return data[a] | data[a + 1] << 8

    def eng(v):
        return region(v) == "engine"

    cand = set()
    for k in range(0, 0xC0, 8):
        for o in (0, 2, 4):
            cand.add(word(0x073E + k + o))
    for a in range(0x03F0, 0x0480, 2):
        cand.add(word(a))
        cand.add(word(a) + 3)
    for base in (0x0682, 0x06BF):
        a = base
        while region(word(a + 1)) in ("engine", "psion-c"):
            cand.add(word(a + 1))
            a += 3
    for a, i in insns.items():
        if (region(a) == "engine" and i.mnem == "mov" and i.ops[0][0] == "reg"
                and i.ops[0][1] == 16 and i.ops[1][0] == "imm"):
            cand.add(i.ops[1][2])
    out = []
    for v in sorted(cand):
        if not eng(v) or v in insns:
            continue
        if any(a in insns and a < v < a + insns[a].length for a in range(v - 6, v)):
            continue
        out.append(v)
    return out


def trace_full(code, cov, data):
    """trace_with_cov, plus the table seeds, until nothing new is found."""
    (result, seeds) = trace_with_cov(code, cov)
    seeds = [0] + seeds
    rejected = set()
    while True:
        extra = table_seeds(code, data, result[0])
        extra = [e for e in extra if e not in seeds]
        if not extra:
            return result, [x for x in seeds[1:] if x not in rejected]
        # Keep only seeds whose code decodes without problems in the
        # engine (some table words are data: e.g. 0414 lies before the
        # per-ply table's base); the others are remembered as rejected.
        # (Problems in Psion's code, e.g. the overlay area, do not count.)
        for e in extra:
            trial = trace(code, [e])
            seeds.append(e)
            if any(region(a) == "engine" for a, _, _ in trial[5]):
                rejected.add(e)
        result = trace(code, [x for x in seeds if x not in rejected])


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
        result, seeds = trace_full(code, cov, load_data())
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
