#!/usr/bin/env python3
"""Stack effects of the lifted routines: how each one uses the 8086 stack.

For each routine (see lift.FuncLifter) the stack is followed
symbolically from the routine's entry, where SP points at its return
address (offset 0). Values are:

  RA        the routine's own return address
  IN+q      the word that was at offset q > 0 on entry (the caller's stack)
  #xxxx     a constant
  SP+o      an address on the stack (offset o from the entry SP)
  ?         anything else

and they are followed through the registers, the stack slots and memory
at fixed addresses (such as 5A4C, where make keeps its return address).

Each way a routine leaves is an exit: control goes to a value (a ret
pops it; an indirect jump goes to it) with SP at a landing offset. A
plain return is (RA, +2). Make returns through [5A4C] with SP lower,
leaving its undo data: (RA, 2 - k). A routine that pops its return
address and returns again goes back to its caller's caller: (IN+2, +4).
At a call, the callee's exits are mapped into the caller's frame, so
such effects carry over.

Also recorded: the slots of the caller's stack that a routine reads or
writes (other than by pop), switches of SP to another stack (mov sp,
xchg sp), and places where the stack depth differs by path.

Usage: tools/stackfx.py [routine ...]   (all routines by default)
"""

import os
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import x86      # noqa: E402

UNK = None


def show(v):
    if v is UNK:
        return "?"
    k = v[0]
    if k == "RA":
        return "RA"
    if k == "IN":
        return f"IN+{v[1]}"
    if k == "C":
        return f"#{v[1]:04X}"
    if k == "SP":
        return f"SP{v[1]:+d}"
    return str(v)


def r16(o):
    """16-bit register name of a 16-bit register operand, else None."""
    if o[0] == "reg" and o[1] == 16:
        return x86.REG16[o[2]]
    return None


def r8base(o):
    if o[0] == "reg" and o[1] == 8:
        return x86.REG16[o[2] & 3]
    return None


class State:
    """Registers (16-bit, by name), SP offset, stack slots, fixed cells."""
    __slots__ = ("regs", "sp", "slots", "cells")

    def __init__(self, regs, sp, slots, cells):
        self.regs, self.sp, self.slots, self.cells = regs, sp, slots, cells

    def copy(self):
        return State(dict(self.regs), self.sp, dict(self.slots), dict(self.cells))

    def key(self):
        return (tuple(sorted(self.regs.items())), self.sp,
                tuple(sorted(self.slots.items())), tuple(sorted(self.cells.items())))


def entry_state():
    return State({}, 0, {0: ("RA",)}, {})


def slot_value(st, o):
    if o in st.slots:
        return st.slots[o]
    if o > 0 and o % 2 == 0:
        return ("IN", o)
    return UNK


def join(a, b):
    """Join two states; also returns whether the stack depth differed."""
    regs = {k: v for k, v in a.regs.items() if b.regs.get(k, UNK) == v}
    cells = {k: v for k, v in a.cells.items() if b.cells.get(k, UNK) == v}
    if a.sp == b.sp and a.sp is not UNK:
        slots = {k: v for k, v in a.slots.items() if b.slots.get(k, "x") == v}
        # A slot only one side wrote is unknown, unless it holds the
        # entry value on the other side.
        return State(regs, a.sp, slots, cells), False
    return State(regs, UNK, {}, cells), True


class Summary:
    def __init__(self):
        self.exits = set()          # (value, landing offset)
        self.unknown = defaultdict(set)   # reason -> addresses
        self.caller_slots = defaultdict(set)   # "read"/"write" -> offsets
        self.switches = set()       # addresses that switch SP away
        self.conflicts = set()      # addresses where the depth differs
        self.cells = set()          # fixed addresses written

    def key(self):
        return (frozenset(self.exits), frozenset((k, frozenset(v)) for k, v in self.unknown.items()),
                frozenset((k, frozenset(v)) for k, v in self.caller_slots.items()),
                frozenset(self.switches), frozenset(self.conflicts), frozenset(self.cells))


class StackEffects:
    def __init__(self, lifter):
        self.L = lifter
        self.insns = lifter.insns
        self.sum = {e: Summary() for e in lifter.entries}
        # Fixed cells each routine may write (with its callees), so a call
        # forgets what it knew about them.
        self.cell_writes = self.find_cell_writes()
        for _ in range(50):
            changed = False
            for e in sorted(lifter.entries):
                s = self.analyse(e)
                if s.key() != self.sum[e].key():
                    self.sum[e] = s
                    changed = True
            if not changed:
                break
        else:
            raise RuntimeError("no fixpoint")

    def find_cell_writes(self):
        own, calls = {}, {}
        for e in self.L.entries:
            w, c = set(), set()
            for a in self.L.bodies[e]:
                ins = self.insns[a]
                for o in ins.ops[:1]:
                    if o[0] == "mem" and o[2] is None and ins.mnem not in (
                            "cmp", "test", "push", "jmp", "call") or \
                            (ins.mnem == "pop" and o[0] == "mem" and o[2] is None):
                        w.add(o[3] & 0xFFFF)
                if ins.mnem == "xchg":
                    for o in ins.ops:
                        if o[0] == "mem" and o[2] is None:
                            w.add(o[3] & 0xFFFF)
                if ins.mnem == "call" and ins.ops[0][0] == "rel":
                    c.add(ins.ops[0][1])
                for s in self.L.succ(ins):
                    if s not in self.L.bodies[e] and s in self.L.entries:
                        c.add(s)
            own[e], calls[e] = w, c
        tot = {e: set(w) for e, w in own.items()}
        changed = True
        while changed:
            changed = False
            for e in tot:
                n = set(tot[e])
                for c in calls[e]:
                    n |= tot.get(c, set())
                if n != tot[e]:
                    tot[e] = n
                    changed = True
        return tot

    # --- abstract execution -------------------------------------------

    def get(self, st, o, sm, a):
        """Value of a read operand."""
        k = o[0]
        if k == "imm":
            return ("C", o[2] & 0xFFFF)
        if k == "reg":
            if o[1] == 16:
                n = x86.REG16[o[2]]
                return ("SP", st.sp) if n == "sp" and st.sp is not UNK else (
                    UNK if n == "sp" else st.regs.get(n, UNK))
            return UNK
        if k == "mem":
            off = self.stack_addr(st, o)
            if off is not None:
                if off > 0:
                    sm.caller_slots["read"].add(off)
                return slot_value(st, off) if o[1] == 16 else UNK
            if o[2] is None and o[1] == 16:
                return st.cells.get(o[3] & 0xFFFF, UNK)
            return UNK
        return UNK

    def stack_addr(self, st, o):
        """Offset of a memory operand on the stack, if its address is one."""
        _, size, base, disp, _ = o
        if base is None:
            return None
        parts = base.split("+")
        offs, other = [], []
        for p in parts:
            v = st.regs.get(p, UNK)
            if v is not UNK and v[0] == "SP" and v[1] is not UNK:
                offs.append(v[1])
            else:
                other.append(p)
        if len(offs) == 1 and not other:
            return offs[0] + disp
        return None

    def put(self, st, o, v, sm):
        k = o[0]
        if k == "reg":
            if o[1] == 16:
                n = x86.REG16[o[2]]
                if n == "sp":
                    if v is not UNK and v[0] == "SP":
                        st.sp = v[1]
                    else:
                        st.sp = UNK
                        sm.switches.add(self.a)
                        st.slots = {}
                else:
                    st.regs[n] = v
            else:
                st.regs[r8base(o)] = UNK
        elif k == "mem":
            off = self.stack_addr(st, o)
            if off is not None:
                if off > 0:
                    sm.caller_slots["write"].add(off)
                st.slots[off] = v if o[1] == 16 else UNK
                if o[1] == 8:
                    st.slots.pop(off - 1, None)
            elif o[2] is None:
                c = o[3] & 0xFFFF
                sm.cells.add(c)
                st.cells[c] = v if o[1] == 16 else UNK
                st.cells.pop(c - 1, None)
                if o[1] == 8:
                    st.cells.pop(c, None)
                    st.cells[c] = UNK
            # Other writes could hit the stack or the cells: assume not
            # (the engine's data is in DS below the stack).

    def exit(self, st, value, landing, sm, a, reason):
        if landing is UNK or value is UNK:
            sm.unknown[reason].add(a)
        else:
            sm.exits.add((value, landing))

    def step(self, st, ins, sm, e):
        """Abstract execution of one instruction: list of (succ, state)
        pairs, and exits recorded in sm."""
        m, ops = ins.mnem, ins.ops
        L = self.L
        a = ins.addr
        self.a = a
        nxt = ins.next
        if m == "push":
            v = self.get(st, ops[0], sm, a)
            if st.sp is not UNK:
                st.sp -= 2
                st.slots[st.sp] = v
            return [(nxt, st)]
        if m == "pop":
            if st.sp is UNK:
                v = UNK
            else:
                v = slot_value(st, st.sp)
                st.slots.pop(st.sp, None)
                st.sp += 2
            self.put(st, ops[0], v, sm)
            return [(nxt, st)]
        if m == "mov":
            self.put(st, ops[0], self.get(st, ops[1], sm, a), sm)
            return [(nxt, st)]
        if m == "xchg":
            x, y = self.get(st, ops[0], sm, a), self.get(st, ops[1], sm, a)
            self.put(st, ops[0], y, sm)
            self.put(st, ops[1], x, sm)
            return [(nxt, st)]
        if m == "lea":
            off = self.stack_addr(st, ops[1])
            self.put(st, ops[0], ("SP", off) if off is not None else UNK, sm)
            return [(nxt, st)]
        if m in ("add", "sub", "inc", "dec") and r16(ops[0]) is not None:
            n = r16(ops[0])
            cur = self.get(st, ops[0], sm, a)
            if m in ("inc", "dec"):
                d = 1 if m == "inc" else -1
            elif ops[1][0] == "imm":
                d = ops[1][2] if m == "add" else -ops[1][2]
                d = ((d + 0x8000) & 0xFFFF) - 0x8000
            else:
                d = None
            if cur is not UNK and cur[0] in ("SP", "C") and d is not None and cur[1] is not UNK:
                nv = (cur[0], cur[1] + d) if cur[0] == "SP" else ("C", (cur[1] + d) & 0xFFFF)
            else:
                nv = UNK
            if n == "sp" and nv is not UNK:
                old = st.sp
                st.sp = nv[1]
                if d > 0:       # dropped words
                    for o in range(old, st.sp):
                        st.slots.pop(o, None)
            else:
                self.put(st, ops[0], nv, sm)
            return [(nxt, st)]
        if m in ("ret",):
            if st.sp is UNK:
                sm.unknown["ret with unknown SP"].add(a)
            else:
                self.exit(st, slot_value(st, st.sp), st.sp + 2, sm, a, "ret to unknown")
            return []
        if m == "jmp":
            o = ops[0]
            if o[0] == "rel":
                if L.is_engine(o[1]):
                    if o[1] in L.bodies[e]:
                        return [(o[1], st)]
                    return self.tail(st, o[1], sm)
                # A jump to a stub: the host call, then a return (see lift.py).
                if st.sp is UNK:
                    sm.unknown["ret with unknown SP"].add(a)
                else:
                    self.exit(st, slot_value(st, st.sp), st.sp + 2, sm, a, "ret to unknown")
                return []
            v = self.get(st, o, sm, a)
            if v is not UNK and v[0] == "C" and v[1] in self.insns:
                t = v[1]
                if t in L.bodies[e]:
                    return [(t, st)]
                if t in L.entries:
                    return self.tail(st, t, sm)
            self.exit(st, v, st.sp, sm, a, "indirect jmp to unknown")
            return []
        if m == "call":
            o = ops[0]
            if o[0] == "rel" and L.is_engine(o[1]):
                return self.call(st, o[1], nxt, sm, a)
            if o[0] == "rel":       # host call: plain
                self.clobber(st, None)
                return [(nxt, st)]
            sm.unknown["indirect call (assumed plain)"].add(a)
            self.get(st, o, sm, a)
            self.clobber(st, None)
            return [(nxt, st)]
        # Everything else: writes per regsig, values unknown.
        import regsig
        u, d = regsig.use_def(ins)
        for op in ops:
            if op[0] == "mem":
                self.get(st, op, sm, a)
        if "sp" in d and m not in ("push", "pop"):
            st.sp = UNK
            sm.switches.add(a)
        for r in d:
            if r in x86.REG16 and r != "sp":
                st.regs[r] = UNK
        if ops and ops[0][0] == "mem" and m not in ("cmp", "test"):
            self.put(st, ops[0], UNK, sm)
        if m in ("stosb", "stosw", "movsb", "movsw"):
            pass
        succ = self.L.succ(ins)
        if m in x86.JCC or m in ("loop", "jcxz"):
            return [(s, st.copy()) for s in succ]
        return [(s, st) for s in succ]

    def clobber(self, st, callee):
        """After a call: registers unknown, cells the callee may write
        forgotten."""
        st.regs = {}
        cw = self.cell_writes.get(callee, None) if callee is not None else None
        if cw is None:
            st.cells = {}
        else:
            for c in cw:
                st.cells.pop(c, None)
                st.cells.pop(c - 1, None)

    def map_value(self, v, base, st):
        """A callee's value, whose entry SP is our offset base."""
        if v[0] == "RA":
            return slot_value(st, base)
        if v[0] == "IN":
            return slot_value(st, base + v[1])
        if v[0] == "SP":
            return ("SP", base + v[1])
        return v

    def call(self, st, g, nxt, sm, a):
        if st.sp is UNK:
            sm.unknown["call with unknown SP"].add(a)
            self.clobber(st, g)
            return [(nxt, st)]
        st.sp -= 2
        st.slots[st.sp] = ("C", nxt)
        return self.apply(st, g, sm, a)

    def tail(self, st, g, sm):
        if st.sp is UNK:
            sm.unknown["tail jump with unknown SP"].add(self.a)
            return []
        return self.apply(st, g, sm, self.a)

    def apply(self, st, g, sm, a):
        """Run callee g's summary from our state, whose SP is g's entry."""
        gs = self.sum[g]
        base = st.sp
        out = []
        if any(r != "indirect call (assumed plain)" for r in gs.unknown) or gs.switches:
            sm.unknown[f"calls {g:04X}, whose stack use is not fully known"].add(a)
        for kind, offs in gs.caller_slots.items():
            for q in offs:
                o = base + q
                if o > 0:
                    sm.caller_slots[kind].add(o)
        for v, land in gs.exits:
            mv = self.map_value(v, base, st)
            n = st.copy()
            self.clobber(n, g)
            # Slots the callee popped are gone; what it pushed is unknown.
            newsp = base + land
            for o in list(n.slots):
                if o < newsp:
                    del n.slots[o]
            n.sp = newsp
            if mv is not UNK and mv[0] == "C" and mv[1] in self.L.bodies[self.cur]:
                out.append((mv[1], n))
            elif mv is not UNK and mv[0] == "C" and mv[1] in self.L.entries:
                out.extend(self.apply(n, mv[1], sm, a) if False else [])
                sm.unknown["returns into another routine"].add(a)
            else:
                self.exit(n, mv, newsp, sm, a, f"{g:04X} returns to an unknown address")
        return out

    # Paths that reach an instruction with different stack depths are
    # followed separately (make pushes undo data of a size that depends on
    # the move), up to MAX_DEPTHS depths per instruction.
    MAX_DEPTHS = 40

    def analyse(self, e):
        self.cur = e
        sm = Summary()
        states = {e: {0: entry_state()}}
        todo = [(e, 0)]
        while todo:
            a, k = todo.pop()
            if k not in states[a]:
                continue
            st = states[a][k].copy()
            ins = self.insns[a]
            for s, ns in self.step(st, ins, sm, e):
                if s not in self.L.bodies[e]:
                    if s in self.L.entries:
                        self.tail(ns, s, sm)
                    continue
                here = states.setdefault(s, {})
                if len(here) > 1 or (here and ns.sp not in here):
                    sm.conflicts.add(s)
                if ns.sp in here:
                    old = here[ns.sp]
                    j, _ = join(old, ns)
                    if j.key() == old.key():
                        continue
                    here[ns.sp] = j
                elif len(here) >= self.MAX_DEPTHS and UNK not in here:
                    # Too many depths: give up on this instruction's SP.
                    u = State({}, UNK, {}, {})
                    for o in list(here.values()):
                        u, _ = join(u, o) if False else (State({}, UNK, {}, {}), True)
                    states[s] = {UNK: u}
                    sm.unknown["too many stack depths"].add(s)
                    todo.append((s, UNK))
                    continue
                elif UNK in here:
                    continue
                else:
                    here[ns.sp] = ns.copy()
                todo.append((s, ns.sp))
        return sm

    # --- report -------------------------------------------------------

    def describe(self, e):
        from math import gcd
        s = self.sum[e]
        out = []
        ex = []
        by = defaultdict(list)
        for v, land in s.exits:
            by[v].append(land)
        for v in sorted(by, key=show):
            lands = sorted(set(by[v]))
            if len(lands) > 2:
                g = 0
                for x in lands[1:]:
                    g = gcd(g, x - lands[0])
                spread = f"{lands[0] - 2:+d} .. {lands[-1] - 2:+d} in steps of {g}"
            else:
                spread = None
            if v == ("RA",):
                if spread:
                    ex.append(f"returns with SP {spread}")
                else:
                    for land in lands:
                        d = land - 2
                        ex.append("returns" if d == 0 else
                                  f"returns, SP {d:+d} ({'leaves' if d < 0 else 'drops'} {abs(d)} bytes)")
            elif v[0] == "IN":
                ex.append(f"goes to the word at caller's SP{v[1] - 2:+d}, SP at caller's "
                          + (spread or ", ".join(f"{x - 2:+d}" for x in lands)))
            else:
                ex.append(f"goes to {show(v)}, SP at " + (spread or ", ".join(f"{x:+d}" for x in lands)))
        out.append("exits: " + ("; ".join(ex) if ex else "none known"))
        for kind in ("read", "write"):
            if s.caller_slots.get(kind):
                out.append(f"{kind}s caller's stack at SP" +
                           ", ".join(f"{o - 2:+d}" for o in sorted(s.caller_slots[kind])))
        if s.switches:
            out.append("switches SP: " + ", ".join(f"{a:04X}" for a in sorted(s.switches)))
        if s.conflicts:
            out.append(f"depth differs by path at {len(s.conflicts)} instructions, from "
                       f"{min(s.conflicts):04X}")
        for reason, where in sorted(s.unknown.items()):
            w = sorted(where)
            out.append(f"{reason}: " + ", ".join(f"{a:04X}" for a in w[:8])
                       + (f" and {len(w) - 8} more" if len(w) > 8 else ""))
        return out


def load():
    import codemap
    import lift
    code = codemap.load()
    cov = codemap.load_cov(os.path.join(lift.root, "validation", "coverage-search.txt"))
    (insns, *_), _ = codemap.trace_full(code, cov, codemap.load_data())
    eng = {a: i for a, i in insns.items() if codemap.region(a) == "engine"}
    return lift.FuncLifter(code, eng, [0x1C5C, 0x0C26],
                           [int(x, 16) for x in lift.STOPS.split(",")])


def main():
    L = load()
    S = StackEffects(L)
    which = [int(x, 16) for x in sys.argv[1:]] or sorted(L.entries)
    for e in which:
        d = S.describe(e)
        plain = d == ["exits: returns"]
        if len(sys.argv) > 1 or not plain:
            print(f"{e:04X}")
            for line in d:
                print("    " + line)
    if len(sys.argv) == 1:
        n = sum(1 for e in L.entries if S.describe(e) == ["exits: returns"])
        print(f"\n{n} of {len(L.entries)} routines only return plainly")


if __name__ == "__main__":
    main()
