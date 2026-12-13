#!/usr/bin/env python3
"""Register signatures of the lifted routines (used by tools/lift.py).

For each instruction: the registers and flags it reads and writes, as the
lifter translates it. For each routine (see lift.FuncLifter):

- clean: a plain routine. Its stack depth is the same on every path, it
  returns at the depth it was called with, it never writes SP other than
  by push and pop, it has no indirect jumps or calls, no host calls, no
  stop points or trace hooks, and it calls (or jumps to) only clean
  routines. Such a routine always returns to its caller, so nothing but
  its caller sees its registers.
- touched: the registers and flags it or the routines it calls may read
  or write. A clean routine passes only these.
- inputs: those it may read before writing them (live on entry).
- outputs: those it may write that a caller may read after the call.

Units: the eight 16-bit registers (a write to AL or AH counts as a read
and a write of AX) and the flags CF, ZF, SF, PF and DF.

Usage: tools/regsig.py (prints the signatures)
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import x86  # noqa: E402

REGS = ["ax", "bx", "cx", "dx", "si", "di", "bp", "sp"]
FLAGS = ["cf", "zf", "sf", "pf", "df"]
ALL = frozenset(REGS + FLAGS)
ARITH = frozenset(["cf", "zf", "sf", "pf"])
COND = {"je": {"zf"}, "jne": {"zf"}, "js": {"sf"}, "jns": {"sf"},
        "jb": {"cf"}, "jae": {"cf"}, "jbe": {"cf", "zf"}, "ja": {"cf", "zf"},
        "jp": {"pf"}, "jnp": {"pf"}}


def addr_regs(o):
    """Registers an operand's address uses."""
    if o[0] == "mem" and o[2]:
        return set(o[2].split("+"))
    return set()


def reg_of(o):
    """(16-bit register, partial) for a register operand, else None."""
    if o[0] != "reg":
        return None
    if o[1] == 16:
        return x86.REG16[o[2]], False
    return x86.REG16[o[2] & 3], True


def read(o):
    r = reg_of(o)
    return ({r[0]} if r else set()) | addr_regs(o)


def write(o):
    """(uses, defs) of writing an operand: a partial write reads too."""
    r = reg_of(o)
    if r is None:
        return addr_regs(o), set()
    return ({r[0]} if r[1] else set()), {r[0]}


def use_def(ins):
    """(uses, defs) of one instruction, not counting calls and returns."""
    m, ops = ins.mnem, ins.ops
    u, d = set(), set()

    def wr(o):
        a, b = write(o)
        u.update(a)
        d.update(b)

    if m == "nop":
        pass
    elif m in ("mov", "lea"):
        u |= read(ops[1]) if m == "mov" else addr_regs(ops[1])
        wr(ops[0])
    elif m == "xchg":
        for o in ops:
            u |= read(o)
            wr(o)
    elif m in ("add", "sub", "and", "or", "xor", "cmp", "test"):
        u |= read(ops[0]) | read(ops[1])
        if m not in ("cmp", "test"):
            wr(ops[0])
        d |= ARITH
    elif m in ("inc", "dec"):
        u |= read(ops[0])
        wr(ops[0])
        d |= {"zf", "sf", "pf"}
    elif m == "neg":
        u |= read(ops[0])
        wr(ops[0])
        d |= ARITH
    elif m == "not":
        u |= read(ops[0])
        wr(ops[0])
    elif m in ("shl", "shr", "sar", "rol", "ror"):
        u |= read(ops[0])
        wr(ops[0])
        fl = ARITH if m in ("shl", "shr", "sar") else {"cf"}
        if ops[1][0] == "imm":
            d |= fl
        else:                       # a count of 0 leaves the flags
            u |= {"cx"} | fl
            d |= fl
    elif m == "mul":
        u |= {"ax"} | read(ops[0])
        d |= {"ax", "zf", "cf"} | ({"dx"} if ops[0][1] == 16 else set())
    elif m == "div":
        u |= {"ax"} | read(ops[0]) | ({"dx"} if ops[0][1] == 16 else set())
        d |= {"ax"} | ({"dx"} if ops[0][1] == 16 else set())
    elif m == "cbw":
        u |= {"ax"}
        d |= {"ax"}
    elif m == "xlat":
        u |= {"ax", "bx"}
        d |= {"ax"}
    elif m in ("lodsb", "lodsw", "stosb", "stosw", "movsb", "movsw"):
        u |= {"df"}
        if m.startswith("lods"):
            u |= {"si"} | ({"ax"} if m == "lodsb" else set())
            d |= {"si", "ax"}
        elif m.startswith("stos"):
            u |= {"di", "ax"}
            d |= {"di"}
        else:
            u |= {"si", "di"}
            d |= {"si", "di"}
        if ins.rep:
            u |= {"cx", "si", "di"} & (u | d) | {"cx"}
            d |= {"cx"}
            # rep may run zero times: what it writes may keep its value.
            u |= d
    elif m in ("cld", "std"):
        d |= {"df"}
    elif m == "push":
        u |= read(ops[0]) | {"sp"}
        d |= {"sp"}
    elif m == "pop":
        u |= {"sp"}
        d |= {"sp"}
        wr(ops[0])
    elif m in COND:
        u |= COND[m]
    elif m == "loop":
        u |= {"cx"}
        d |= {"cx"}
    elif m == "jcxz":
        u |= {"cx"}
    elif m in ("jmp", "call", "ret"):
        if ops and ops[0][0] != "rel":
            u |= read(ops[0])
        u |= {"sp"} if m != "jmp" else set()
        d |= {"sp"} if m != "jmp" else set()
    else:
        raise ValueError(f"no use/def for {ins.text()}")
    return u, d


class Signatures:
    def __init__(self, lifter):
        self.L = lifter
        self.insns = lifter.insns
        self.why = {}           # routine -> why it is not plain
        self.calls = {}         # routine -> engine routines it calls
        self.tails = {}         # routine -> routines it jumps to (tail calls)
        self.plain = {e: self.is_plain(e) for e in lifter.entries}
        self.find_clean()
        self.find_touched()
        self.find_inputs()
        self.find_outputs()

    # A routine whose own code is plain (see the module's comment), not
    # counting its callees.
    def is_plain(self, e):
        L, body = self.L, self.L.bodies[e]
        calls, tails = set(), set()
        depth, todo = {e: 0}, [e]
        why = {}

        def bad(kind, a):
            why.setdefault(kind, set()).add(a)

        while todo:
            a = todo.pop()
            ins, dp = self.insns[a], depth[a]
            m, ops = ins.mnem, ins.ops
            if a in L.stops:
                bad("stop point", a)
            if a in L.trace:
                bad("trace hook", a)
            if m in ("jmp", "call") and ops[0][0] != "rel":
                bad(f"indirect {m}", a)
            if m in ("jmp", "call") and ops[0][0] == "rel" and not L.is_engine(ops[0][1]):
                bad("host call", a)
            if m == "call" and ops[0][0] == "rel" and L.is_engine(ops[0][1]):
                calls.add(ops[0][1])
            u, d = use_def(ins)
            if "sp" in d and m not in ("push", "pop", "call", "ret"):
                bad("writes SP", a)
            nd = dp + {"push": 2, "pop": -2}.get(m, 0)
            if nd < 0 <= dp:
                bad("pops its return address", a)
            elif m == "ret" and dp != 0:
                bad("returns with data on the stack", a)
            for s in L.succ(ins):
                if s not in body:
                    tails.add(s)
                    if nd != 0:
                        bad("jumps on with a different stack", a)
                    continue
                if s in depth:
                    if depth[s] != nd:
                        bad("stack depth differs by path", s)
                    continue
                depth[s] = nd
                todo.append(s)
        self.calls[e], self.tails[e] = calls, tails
        self.why[e] = why
        return not why

    def find_clean(self):
        clean = {e for e, p in self.plain.items() if p}
        changed = True
        while changed:
            changed = False
            for e in sorted(clean):
                if not (self.calls[e] | self.tails[e]) <= clean:
                    clean.discard(e)
                    changed = True
        self.clean = clean
        for e in self.L.entries:
            if self.plain[e] and e not in clean:
                self.why[e]["calls or jumps to a routine that is not clean"] = \
                    (self.calls[e] | self.tails[e]) - clean

    def comment(self, e):
        """The signature of routine e, as lines of a C comment."""
        if e in self.clean:
            return [f"Routine {e:04X}: in {fmt(self.inputs[e])}; "
                    f"out {fmt(self.outputs[e])}; touches {fmt(self.touched[e])}."]
        lines = [f"Routine {e:04X}, not clean:"]
        for kind, where in sorted(self.why[e].items()):
            lines.append(f"- {kind}: {', '.join(f'{a:04X}' for a in sorted(where))}")
        return lines

    def find_touched(self):
        own = {}
        for e in self.L.entries:
            s = {"sp"}
            for a in self.L.bodies[e]:
                u, d = use_def(self.insns[a])
                s |= u | d
            own[e] = s
        t = {e: (set(own[e]) if e in self.clean else set(ALL)) for e in self.L.entries}
        changed = True
        while changed:
            changed = False
            for e in self.clean:
                n = set(own[e])
                for c in self.calls[e] | self.tails[e]:
                    n |= t[c]
                if n != t[e]:
                    t[e] = n
                    changed = True
        self.touched = {e: frozenset(v) for e, v in t.items()}

    def flow(self, e, live_out_ret):
        """Liveness in routine e: live-in at each instruction."""
        L, body = self.L, self.L.bodies[e]
        live = {a: set() for a in body}
        changed = True
        order = sorted(body, reverse=True)
        while changed:
            changed = False
            for a in order:
                ins = self.insns[a]
                m, ops = ins.mnem, ins.ops
                out = set()
                for s in L.succ(ins):
                    out |= live[s] if s in body else self.inputs.get(s, ALL)
                if m == "ret":
                    out = set(live_out_ret)
                u, d = use_def(ins)
                if m == "call" and ops[0][0] == "rel" and L.is_engine(ops[0][1]):
                    # A callee may or may not write what it touches.
                    u = u | self.inputs.get(ops[0][1], ALL)
                    n = u | out
                else:
                    n = u | (out - d)
                if n != live[a]:
                    live[a] = n
                    changed = True
        return live

    def find_inputs(self):
        self.inputs = {e: (set() if e in self.clean else set(ALL)) for e in self.L.entries}
        changed = True
        while changed:
            changed = False
            for e in sorted(self.clean):
                live = self.flow(e, self.touched[e])
                n = live[e] & self.touched[e]
                if n != self.inputs[e]:
                    self.inputs[e] = n
                    changed = True

    def find_outputs(self):
        """What callers may read of what a clean routine touches."""
        out = {e: set() for e in self.clean}
        changed = True
        while changed:
            changed = False
            for f in self.L.entries:
                ret_live = out.get(f, ALL) if f in self.clean else ALL
                live = self.flow(f, ret_live)
                for a in self.L.bodies[f]:
                    ins = self.insns[a]
                    if ins.mnem == "call" and ins.ops[0][0] == "rel":
                        g = ins.ops[0][1]
                        if g in out:
                            n = out[g] | (live.get(ins.next, ALL) & self.touched[g])
                            if n != out[g]:
                                out[g] = n
                                changed = True
                for g in self.tails[f]:
                    if g in out:
                        n = out[g] | (set(ret_live) & self.touched[g])
                        if n != out[g]:
                            out[g] = n
                            changed = True
        self.outputs = {e: frozenset(v) for e, v in out.items()}


def fmt(s):
    return " ".join(x for x in REGS + FLAGS if x in s) or "-"


def main():
    import codemap
    import lift
    code = codemap.load()
    cov = codemap.load_cov(os.path.join(lift.root, "validation", "coverage-search.txt"))
    (insns, *_), _ = codemap.trace_full(code, cov, codemap.load_data())
    eng = {a: i for a, i in insns.items() if codemap.region(a) == "engine"}
    L = lift.FuncLifter(code, eng, [0x1C5C, 0x0C26],
                        [int(x, 16) for x in lift.STOPS.split(",")])
    S = Signatures(L)
    print(f"{len(S.clean)} clean routines of {len(L.entries)}")
    for e in sorted(L.entries):
        if e in S.clean:
            print(f"{e:04X}  in: {fmt(S.inputs[e]):28} out: {fmt(S.outputs[e]):28} "
                  f"touches: {fmt(S.touched[e])}")
        else:
            print(f"{e:04X}  (not clean)")


if __name__ == "__main__":
    main()
