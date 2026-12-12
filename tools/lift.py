#!/usr/bin/env python3
"""Translate the engine's code in Chess2.ovl to C (engine/lifted.c).

The engine's instructions are found as in tools/codemap.py (a recursive
trace from 0000, plus the entry points from the coverage file). Every
instruction in the engine's regions becomes a label in one C function,
psion_engine_call(). Registers and flags are local variables; memory is
the machine model's data segment (machine/machine.h). Direct jumps
become gotos. Returns and indirect jumps and calls go through a switch
over all instruction addresses ("dispatch"); an address outside the
engine there is a host call (a stub). A direct call or jump to a stub
calls the host directly.

The semantics follow DOSBox (the reference the port is checked
against) where the 8086 leaves something undefined: the flags after
mul, shift counts masked to 5 bits.

Usage: tools/lift.py [--cov validation/coverage-search.txt] [-o engine/lifted.c]
"""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import codemap  # noqa: E402
import x86      # noqa: E402

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

R16 = x86.REG16
R8 = x86.REG8
SENTINEL = 0xFFFF   # return address pushed by psion_engine_call

# Stop points: places in Lang's game loop (23B5..2640) where the adapter
# takes over (see docs/harness.md).
STOPS = "055C,075C,2591,2597,240B,241D,2420,244A,244D,252F,2532,2606,25D2"


class LiftError(Exception):
    pass


def ea(o):
    _, size, base, disp, seg = o
    if seg is not None:
        raise LiftError("segment override")
    if base is None:
        return f"0x{disp & 0xFFFF:04X}"
    s = base
    if disp:
        s += f"+0x{disp & 0xFFFF:04X}" if disp > 0 else f"-0x{-disp:X}"
    return f"(uint16_t)({s})"


def rd(o):
    k = o[0]
    if k == "reg":
        n = o[2]
        if o[1] == 16:
            return R16[n]
        return f"(uint8_t){R16[n & 3]}" if n < 4 else f"(uint8_t)({R16[n & 3]} >> 8)"
    if k == "imm":
        return f"0x{o[2]:X}"
    if k == "mem":
        return f"RB({ea(o)})" if o[1] == 8 else f"RW({ea(o)})"
    raise LiftError(f"cannot read {o}")


def wr(o, v):
    k = o[0]
    if k == "reg":
        n = o[2]
        if o[1] == 16:
            return f"{R16[n]} = (uint16_t)({v});"
        r = R16[n & 3]
        if n < 4:
            return f"{r} = (uint16_t)(({r} & 0xFF00) | (uint8_t)({v}));"
        return f"{r} = (uint16_t)(({r} & 0x00FF) | ((uint16_t)(uint8_t)({v}) << 8));"
    if k == "mem":
        return (f"WB({ea(o)}, {v});" if o[1] == 8 else f"WW({ea(o)}, {v});")
    raise LiftError(f"cannot write {o}")


def size_of(ins):
    for o in ins.ops:
        if o[0] in ("reg", "mem") and o[1] in (8, 16):
            return o[1]
    raise LiftError("no operand size")


def szf(res, size):
    """ZF, SF, PF from a result expression (already masked)."""
    return (f"zf = ({res}) == 0; sf = ({res}) >> {size - 1}; "
            f"pf = psion_parity[(uint8_t)({res})];")


class Lifter:
    def __init__(self, code, insns, trace=(), stops=()):
        self.code = code
        self.insns = insns            # addr -> Insn, engine only
        self.trace = set(trace)       # addresses with a psion_trace() hook
        self.stops = set(stops)       # addresses where psion_engine_run can stop
        self.out = []

    def is_engine(self, a):
        return a in self.insns

    def emit(self, s):
        self.out.append(s)

    def goto(self, a):
        if self.is_engine(a):
            return f"goto L_{a:04X};"
        raise LiftError(f"jump to {a:04X} outside the engine")

    def lift(self, ins):
        m, ops = ins.mnem, ins.ops
        nxt = ins.next
        e = self.emit
        if ins.lock:
            raise LiftError("lock")
        if m == "nop":
            pass
        elif m == "mov":
            e(wr(ops[0], rd(ops[1])))
        elif m == "xchg":
            e(f"{{ uint16_t t = {rd(ops[0])}; {wr(ops[0], rd(ops[1]))} "
              f"{wr(ops[1], 't')} }}")
        elif m == "lea":
            e(wr(ops[0], ea(ops[1])))
        elif m in ("add", "sub", "cmp", "and", "or", "xor", "test"):
            s = size_of(ins)
            mask = "0xFF" if s == 8 else "0xFFFF"
            a, b = rd(ops[0]), rd(ops[1])
            if m == "add":
                body = (f"uint32_t t = (uint32_t){a} + {b}; cf = t >> {s}; "
                        f"uint32_t r = t & {mask};")
            elif m in ("sub", "cmp"):
                body = (f"uint32_t x = {a}, y = {b}; cf = x < y; "
                        f"uint32_t r = (x - y) & {mask};")
            else:
                op = {"and": "&", "test": "&", "or": "|", "xor": "^"}[m]
                body = f"uint32_t r = ({a}) {op} ({b}); cf = 0;"
            body += " " + szf("r", s)
            if m not in ("cmp", "test"):
                body += " " + wr(ops[0], "r")
            e(f"{{ {body} }}")
        elif m in ("inc", "dec"):
            s = size_of(ins)
            mask = "0xFF" if s == 8 else "0xFFFF"
            op = "+" if m == "inc" else "-"
            e(f"{{ uint32_t r = ({rd(ops[0])} {op} 1) & {mask}; {szf('r', s)} "
              f"{wr(ops[0], 'r')} }}")
        elif m == "neg":
            s = size_of(ins)
            mask = "0xFF" if s == 8 else "0xFFFF"
            e(f"{{ uint32_t x = {rd(ops[0])}; cf = x != 0; "
              f"uint32_t r = (0u - x) & {mask}; {szf('r', s)} {wr(ops[0], 'r')} }}")
        elif m == "not":
            s = size_of(ins)
            mask = "0xFF" if s == 8 else "0xFFFF"
            e(wr(ops[0], f"(~{rd(ops[0])}) & {mask}"))
        elif m in ("shl", "shr", "sar", "rol", "ror"):
            self.shift(ins)
        elif m == "mul":
            s = size_of(ins)
            if s == 8:
                e(f"{{ ax = (uint16_t)((uint8_t)ax * {rd(ops[0])}); "
                  f"zf = (uint8_t)ax == 0; cf = (ax & 0xFF00) != 0; }}")
            else:
                e(f"{{ uint32_t t = (uint32_t)ax * {rd(ops[0])}; ax = (uint16_t)t; "
                  f"dx = (uint16_t)(t >> 16); zf = ax == 0; cf = dx != 0; }}")
        elif m == "div":
            s = size_of(ins)
            fault = f"{{ SAVE; psion_fault(0x{ins.addr:04X}, \"division fault\"); }}"
            if s == 8:
                e(f"{{ uint32_t v = {rd(ops[0])}; if (v == 0 || ax / v > 0xFF) {fault} "
                  f"ax = (uint16_t)(((ax % v) << 8) | (ax / v)); }}")
            else:
                e(f"{{ uint32_t v = {rd(ops[0])}; uint32_t n = ((uint32_t)dx << 16) | ax; "
                  f"if (v == 0 || n / v > 0xFFFF) {fault} "
                  f"ax = (uint16_t)(n / v); dx = (uint16_t)(n % v); }}")
        elif m == "cbw":
            e("ax = (uint16_t)(int16_t)(int8_t)ax;")
        elif m == "xlat":
            e("ax = (uint16_t)((ax & 0xFF00) | RB((uint16_t)(bx + (uint8_t)ax)));")
        elif m in ("lodsb", "lodsw", "stosb", "stosw", "movsb", "movsw"):
            self.string(ins)
        elif m == "cld":
            e("df = 0;")
        elif m == "std":
            e("df = 1;")
        elif m == "push":
            e(f"{{ uint16_t v = {rd(ops[0])}; sp -= 2; WW(sp, v); }}")
        elif m == "pop":
            e(f"{{ uint16_t v = RW(sp); sp += 2; {wr(ops[0], 'v')} }}")
        elif m in x86.JCC or m in ("loop", "jcxz"):
            cond = {"je": "zf", "jne": "!zf", "js": "sf", "jns": "!sf",
                    "jb": "cf", "jae": "!cf", "jbe": "(cf || zf)",
                    "ja": "(!cf && !zf)", "jp": "pf", "jnp": "!pf",
                    "jcxz": "cx == 0"}.get(m)
            t = ops[0][1]
            if m == "loop":
                e(f"if (--cx != 0) {self.goto(t)}")
            elif cond is None:
                raise LiftError(m)
            else:
                e(f"if ({cond}) {self.goto(t)}")
        elif m == "jmp":
            o = ops[0]
            if o[0] == "rel":
                if self.is_engine(o[1]):
                    e(self.goto(o[1]))
                else:   # tail jump to a stub
                    e(f"HOST(0x{o[1]:04X}); RET;")
                return
            e(f"ip = {rd(o)}; goto dispatch;")
            return
        elif m == "call":
            o = ops[0]
            if o[0] == "rel":
                if self.is_engine(o[1]):
                    e(f"PUSH(0x{nxt:04X}); {self.goto(o[1])}")
                    return
                e(f"HOST(0x{o[1]:04X});")
            else:
                e(f"ip = {rd(o)}; PUSH(0x{nxt:04X}); goto dispatch;")
                return
        elif m == "ret":
            if ops:
                raise LiftError("ret n")
            e("RET;")
            return
        else:
            raise LiftError(f"no translation for {ins.text()}")
        # fall through
        self.fallthrough(ins)

    def fallthrough(self, ins):
        self.emit(f"/* -> */ {self.goto(ins.next)}" if ins.next != self.following
                  else "")

    def shift(self, ins):
        m, ops = ins.mnem, ins.ops
        s = size_of(ins)
        mask = "0xFF" if s == 8 else "0xFFFF"
        cnt = "1" if ops[1][0] == "imm" else "((uint8_t)cx & 0x1F)"
        x = rd(ops[0])
        if m in ("shl", "shr", "sar"):
            if m == "shl":
                core = (f"cf = ((x << (c - 1)) >> {s - 1}) & 1; "
                        f"uint32_t r = (x << c) & {mask};")
            elif m == "shr":
                core = f"cf = (x >> (c - 1)) & 1; uint32_t r = x >> c;"
            else:
                sx = "(int8_t)" if s == 8 else "(int16_t)"
                core = (f"int32_t v = {sx}x; unsigned cc = c > {s} ? {s} : c; "
                        f"cf = (v >> (cc - 1)) & 1; uint32_t r = (uint32_t)(v >> cc) & {mask};")
            self.emit(f"{{ unsigned c = {cnt}; if (c) {{ uint32_t x = {x}; {core} "
                      f"{szf('r', s)} {wr(ops[0], 'r')} }} }}")
        else:
            # Rotates change only CF (OF is not modelled), as in DOSBox:
            # a count that is a multiple of the width (but not 0) sets CF
            # and leaves the value.
            w = s - 1
            if m == "ror":
                rot = f"r = ((x >> k) | (x << ({s} - k))) & {mask}; cf = r >> {w};"
                whole = f"cf = x >> {w};"
            else:
                rot = f"r = ((x << k) | (x >> ({s} - k))) & {mask}; cf = r & 1;"
                whole = "cf = x & 1;"
            self.emit(f"{{ unsigned c = {cnt}; uint32_t x = {x}, r; unsigned k = c & {w}; "
                      f"if (k) {{ {rot} {wr(ops[0], 'r')} }} else if (c) {{ {whole} }} }}")

    def string(self, ins):
        m = ins.mnem
        w = 2 if m.endswith("w") else 1
        step = f"(df ? -{w} : {w})"
        if m.startswith("lods"):
            body = ("ax = RW(si);" if w == 2 else
                    "ax = (uint16_t)((ax & 0xFF00) | RB(si));") + f" si += {step};"
        elif m.startswith("stos"):
            body = ("WW(di, ax);" if w == 2 else "WB(di, (uint8_t)ax);") + f" di += {step};"
        else:
            body = ("WW(di, RW(si));" if w == 2 else "WB(di, RB(si));") + \
                f" si += {step}; di += {step};"
        if ins.rep == "rep":
            self.emit(f"while (cx != 0) {{ {body} cx--; }}")
        elif ins.rep is None:
            self.emit(f"{{ {body} }}")
        else:
            raise LiftError(f"{ins.rep} {m}")

    def run(self):
        addrs = sorted(self.insns)
        for idx, a in enumerate(addrs):
            ins = self.insns[a]
            self.following = addrs[idx + 1] if idx + 1 < len(addrs) else None
            self.emit(f"L_{a:04X}: /* {ins.text()} */")
            if a in self.stops:
                bit = sorted(self.stops).index(a)
                self.emit(f"if (stops & (1u << {bit})) {{ SAVE; return 0x{a:04X}; }}")
                # Where psion_engine_run goes on from this stop point.
                self.emit(f"B_{a:04X}:")
            if a in self.trace:
                self.emit("#ifdef PSION_TRACE")
                self.emit(f"SAVE; psion_trace(0x{a:04X}, r); LOAD;")
                self.emit("#endif")
            try:
                self.lift(ins)
            except LiftError as ex:
                raise LiftError(f"{a:04X} {ins.text()}: {ex}") from None
        return addrs


HEADER = """\
/* Richard Lang's chess engine of Psion Chess 2.13 (1985), translated to C.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Generated by tools/lift.py from Chess2.ovl (code segment 0259);
 * do not edit. Each label L_xxxx is the instruction at 0259:xxxx, whose
 * assembly is given in the comment. The code runs on the machine model
 * in machine/; it calls out only through psion_host_call() (see
 * psion_engine.h).
 */
#include "psion_engine.h"

#define RB(a) psion_rb(a)
#define RW(a) psion_rw(a)
#define WB(a, v) psion_wb((a), (uint8_t)(v))
#define WW(a, v) psion_ww((a), (uint16_t)(v))
#define PUSH(v) do { sp -= 2; WW(sp, (v)); } while (0)
#define RET do { ip = RW(sp); sp += 2; goto dispatch; } while (0)
#define SAVE do { r->ax = ax; r->bx = bx; r->cx = cx; r->dx = dx; \\
    r->si = si; r->di = di; r->bp = bp; r->sp = sp; r->cf = cf; \\
    r->zf = zf; r->sf = sf; r->pf = pf; r->df = df; } while (0)
#define LOAD do { ax = r->ax; bx = r->bx; cx = r->cx; dx = r->dx; \\
    si = r->si; di = r->di; bp = r->bp; sp = r->sp; cf = r->cf; \\
    zf = r->zf; sf = r->sf; pf = r->pf; df = r->df; } while (0)
#include "psion_stops.h"

#define HOST(a) do { SAVE; if (!psion_host_call((a), r)) { \\
    psion_fault((a), "unknown host address"); } LOAD; } while (0)

static uint16_t run(uint16_t entry, uint32_t stops, int call, struct psion_regs *r)
{
    uint16_t ax, bx, cx, dx, si, di, bp, sp, ip;
    unsigned cf, zf, sf, pf, df;
    LOAD;
    if (call)
        PUSH(0x%04X);
    ip = entry;
    /* Going on from a stop point: past its own check. */
    switch (entry) {
%%s    }
    goto dispatch;
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cov", default=os.path.join(root, "validation",
                                                  "coverage-search.txt"))
    ap.add_argument("-o", default=os.path.join(root, "engine", "lifted.c"))
    ap.add_argument("--stops-header", default=os.path.join(root, "engine", "psion_stops.h"))
    ap.add_argument("--stops", default=STOPS,
                    help="comma-separated addresses where psion_engine_run "
                    "can stop")
    ap.add_argument("--trace", default="1C5C,0C26",
                    help="comma-separated addresses that get a psion_trace() "
                    "hook (compiled with -DPSION_TRACE)")
    args = ap.parse_args()
    code = codemap.load()
    cov = codemap.load_cov(args.cov)
    (insns, *_), _ = codemap.trace_full(code, cov, codemap.load_data())
    eng = {a: i for a, i in insns.items() if codemap.region(a) == "engine"}
    trace = [int(x, 16) for x in args.trace.split(",") if x]
    stops = [int(x, 16) for x in args.stops.split(",") if x]
    lifter = Lifter(code, eng, trace, stops)
    addrs = lifter.run()
    with open(args.o, "w") as f:
        cases = "".join(f"    case 0x{a:04X}: goto B_{a:04X};\n" for a in sorted(stops))
        f.write((HEADER % SENTINEL) % cases)
        for line in lifter.out:
            if line:
                ind = "" if line.startswith(("L_", "#")) else "    "
                f.write(ind + line + "\n")
        f.write("dispatch:\n    switch (ip) {\n")
        for a in addrs:
            f.write(f"    case 0x{a:04X}: goto L_{a:04X};\n")
        f.write(f"    case 0x{SENTINEL:04X}: SAVE; return 0;\n")
        f.write("    default: HOST(ip); RET;\n    }\n}\n\n")
        f.write("void psion_engine_call(uint16_t entry, struct psion_regs *r)\n"
                "{\n    run(entry, 0, 1, r);\n}\n\n"
                "uint16_t psion_engine_run(uint16_t entry, uint32_t stops, struct psion_regs *r)\n"
                "{\n    return run(entry, stops, 0, r);\n}\n")
    with open(args.stops_header, "w") as f:
        f.write("/* Stop points of psion_engine_run(), generated by tools/lift.py.\n"
                " * Each is an instruction in Lang's game loop (see docs/harness.md). */\n"
                "#ifndef PSION_STOPS_H\n#define PSION_STOPS_H\n\n")
        for bit, a in enumerate(sorted(stops)):
            f.write(f"#define PSION_STOP_{a:04X} (1u << {bit})\n")
        f.write("\n#endif\n")
    print(f"{len(addrs)} instructions -> {args.o}")


if __name__ == "__main__":
    main()
