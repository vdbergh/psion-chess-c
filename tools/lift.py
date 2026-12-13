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
import regsig   # noqa: E402
import x86      # noqa: E402

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

R16 = x86.REG16
R8 = x86.REG8
SENTINEL = 0xFFFF   # return address pushed by psion_engine_call

# Stop points: places in Lang's game loop (23B5..2640) where the adapter
# takes over (see docs/harness.md).
STOPS = "055C,075C,2591,2597,240B,241D,2420,244A,244D,252F,2532,2606,25D2"

# Routines rewritten by hand (engine/handwritten.h): entry -> (C function,
# kind). The lifted routine is still generated, as f_xxxx_lifted: f_xxxx
# calls the hand-written one, except for an entry in the middle of the
# routine. With -DPSION_CHECK_HANDWRITTEN, it runs both from the same state
# and checks that they leave the same memory and registers.
#
# Kind "ret": a routine that returns (the C function returns the address
# its ret pops). Kind "jump": a handler that ends with an indirect jump
# (the threaded code of docs/stack.md, pattern 2): the C function returns
# HAND_JUMP | the target, and f_xxxx jumps there as the lifted code would.
# For the check, the lifted version is called with cont = HAND_STOP, and
# then returns at its indirect jumps too. Kind "search": a part of the
# search, whose calls reach the clock and the keyboard, so it is not
# checked call by call (tests/handdiff.sh compares whole searches); it
# returns the address its ret pops, or HAND_JUMP | the target of a
# non-local exit, where f_xxxx goes on in the lifted code.
# An entry may name its live outputs, the registers its callers read
# (e.g. "bp cx si sp"): the check compares those (and memory) only, so the
# readable C need not leave Lang's other values. By default all registers
# and flags are compared.
REGS = ["ax", "bx", "cx", "dx", "si", "di", "bp", "sp", "cf", "zf", "sf", "pf", "df"]


def reg_mask(outs):
    if outs is None:
        return (1 << len(REGS)) - 1
    m = 0
    for name in outs.split():
        m |= 1 << REGS.index(name)
    return m


HANDWRITTEN = {
    0x30B0: ("psion_gen_moves", "ret"),
    0x30B4: ("psion_gen_moves_except", "ret"),
    0x2E2E: ("psion_scan_bishop_white", "jump"),
    0x2E36: ("psion_scan_queen_white", "jump"),
    0x2E3B: ("psion_scan_rook_white", "jump"),
    0x2F6F: ("psion_scan_bishop_black", "jump"),
    0x2F77: ("psion_scan_queen_black", "jump"),
    0x2F7C: ("psion_scan_rook_black", "jump"),
    0x2974: ("psion_evaluate", "ret", "bx cx dx si di bp sp"),
    0x1B1D: ("psion_gives_check", "ret"),
    0x1B46: ("psion_attacked", "ret"),
    0x1B4B: ("psion_attacked_side", "ret"),
    0x1B69: ("psion_attacked_list", "ret"),
    0x1B6F: ("psion_attacked_more", "ret"),
    0x206B: ("psion_check_reply", "ret"),
    0x20B2: ("psion_king_escape", "ret"),
    0x2117: ("psion_capture_checker", "ret"),
    0x2162: ("psion_pinned", "ret"),
    0x21BA: ("psion_interpose", "ret"),
    0x2211: ("psion_en_passant_reply", "ret"),
    0x223D: ("psion_block", "ret"),
    0x1166: ("psion_keep_line", "ret"),
    0x1192: ("psion_copy_line", "ret"),
    0x11A6: ("psion_best_first", "ret"),
    0x1213: ("psion_keep_lines", "ret"),
    0x0D80: ("psion_square_64", "ret"),
    0x0D74: ("psion_square_board", "ret"),
    0x0D49: ("psion_clear_copy_square", "ret"),
    0x28D2: ("psion_next_ply", "ret"),
    0x28FC: ("psion_square_tables", "ret"),
    0x2956: ("psion_copy_board", "ret"),
    0x2953: ("psion_copy_board_5A00", "ret"),
    0x2937: ("psion_search_start", "ret"),
    0x0E84: ("psion_time_used", "ret"),
    0x15CE: ("psion_store_line", "ret"),
    0x15FF: ("psion_store_move", "ret"),
    0x163A: ("psion_check_and_bound", "ret"),
    0x17BC: ("psion_new_bound", "ret"),
    0x195B: ("psion_ply_schedule", "ret"),
    0x1A51: ("psion_move_possible", "ret"),
    0x361C: ("psion_piece_values_plain", "ret"),
    0x3679: ("psion_setup", "ret", "sp df"),
    0x3621: ("psion_piece_values", "ret"),
    0x3648: ("psion_value_rows", "ret"),
    0x377D: ("psion_opening_tables", "ret"),
    0x384B: ("psion_bonus_at", "ret"),
    0x385A: ("psion_malus_at", "ret"),
    0x3869: ("psion_square_tables_a", "ret"),
    0x386E: ("psion_square_tables_b", "ret"),
    0x3896: ("psion_square_table", "ret"),
    0x38B7: ("psion_square_tables_c", "ret"),
    0x38BF: ("psion_square_tables_d", "ret"),
    0x38F1: ("psion_rows_by_bits", "ret"),
    0x390A: ("psion_piece_tables_a", "ret"),
    0x3911: ("psion_piece_tables_b", "ret"),
    0x3942: ("psion_piece_table_castling", "ret"),
    0x3958: ("psion_piece_table", "ret"),
    0x3AC8: ("psion_castled_white", "ret"),
    0x3AF6: ("psion_castled_black", "ret"),
    0x3B22: ("psion_king_list_a", "ret"),
    0x3B27: ("psion_king_list_b", "ret"),
    0x3B4B: ("psion_king_score_a", "ret"),
    0x3B50: ("psion_king_score_b", "ret"),
    0x3B8B: ("psion_shelter_white_a", "ret"),
    0x3B94: ("psion_shelter_white_b", "ret"),
    0x3BA5: ("psion_shelter_pawn_white", "ret"),
    0x3BD5: ("psion_files_ahead_white", "ret"),
    0x3BF2: ("psion_shelter_black_a", "ret"),
    0x3BFB: ("psion_shelter_black_b", "ret"),
    0x3C0C: ("psion_shelter_pawn_black", "ret"),
    0x3C3C: ("psion_files_ahead_black", "ret"),
    0x3C5A: ("psion_king_table_a", "ret"),
    0x3C62: ("psion_king_table_b", "ret"),
    0x3D55: ("psion_pawn_pattern", "ret"),
    0x3D74: ("psion_pawn_pairs", "ret"),
    0x3DA7: ("psion_pawn_neighbours", "ret"),
    0x3E00: ("psion_passed_pawn", "ret"),
    0x3F9D: ("psion_pawn_file", "ret"),
    0x40EA: ("psion_file_tables", "ret"),
    0x4148: ("psion_file_groups", "ret"),
    0x4186: ("psion_random", "ret"),
    0x41A1: ("psion_repetition_twice", "ret"),
    0x41BC: ("psion_repetition", "ret"),
    0x4373: ("psion_origin_square", "ret"),
    0x1C5C: ("psion_make", "search"),
    0x1FB8: ("psion_unmake", "search"),
    0x1633: ("psion_ply_evaluate", "ret", "bx dx si bp sp zf sf"),
    0x1821: ("psion_ply_quiescence", "ret", "bx dx si bp sp zf sf"),
    0x186D: ("psion_ply_quiescence_checks", "ret", "bx dx si bp sp zf sf"),
    0x1895: ("psion_ply_margin_5", "ret", "bx dx si bp sp zf sf"),
    0x18DA: ("psion_ply_margin_8", "ret", "bx dx si bp sp zf sf"),
    0x18FC: ("psion_ply_margin_23", "ret", "bx dx si bp sp zf sf"),
    0x1919: ("psion_ply_margin_44", "ret", "bx dx si bp sp zf sf"),
    0x1934: ("psion_ply_margin_96", "ret", "bx dx si bp sp zf sf"),
    0x0D92: ("psion_subsearch", "search"),
    0x1267: ("psion_iteration_search", "search"),
    0x0FFD: ("psion_search_driver", "search"),
    0x175A: ("psion_ply_budget_4", "search"),
    0x1778: ("psion_ply_budget", "search"),
    0x1796: ("psion_ply_mate", "search"),
}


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

    # Control transfers; FuncLifter overrides them.
    call_falls_through = False

    def save(self):
        return "SAVE;"

    def ret(self):
        return "RET;"

    def indirect_jump(self, target):
        return f"ip = {target}; goto dispatch;"

    def direct_call(self, t, nxt):
        return f"PUSH(0x{nxt:04X}); {self.goto(t)}"

    def indirect_call(self, target, nxt):
        return f"ip = {target}; PUSH(0x{nxt:04X}); goto dispatch;"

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
            if ops[0] == ("reg", 16, 4) and ops[1][0] == "imm":
                # The game loop starts again with an empty stack: the
                # hand-written engine's own stacks are emptied too.
                e("psion_stack_reset();")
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
            fault = f"{{ {self.save()} psion_fault(0x{ins.addr:04X}, \"division fault\"); }}"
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
            e(self.indirect_jump(rd(o)))
            return
        elif m == "call":
            o = ops[0]
            if o[0] == "rel":
                if self.is_engine(o[1]):
                    e(self.direct_call(o[1], nxt))
                    if self.call_falls_through:
                        self.fallthrough(ins)
                    return
                e(f"HOST(0x{o[1]:04X});")
            else:
                e(self.indirect_call(rd(o), nxt))
                if self.call_falls_through:
                    self.fallthrough(ins)
                return
        elif m == "ret":
            if ops:
                raise LiftError("ret n")
            e(self.ret())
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


class FuncLifter(Lifter):
    """Each routine as a C function, with native calls and returns.

    The entries are the targets of direct calls; code that no entry
    reaches without following calls (reached only by indirect jumps or
    calls) becomes an entry too. A routine's body is the code its entry
    reaches by jumps and fall-through; reaching another entry is a tail
    call. A call still pushes its return address on the emulated stack;
    the callee's ret pops an address and returns it, and the caller goes
    on if it is its own continuation. Anything else (a routine that
    returns through a different address, a stop point) is passed up
    unchanged, and run() starts the code at the returned address in the
    routine that owns it (enter()). Going on in any frame that waits for
    the address is exact: all the registers, SP too, come from the
    machine state, and a frame holds only where to go on.

    Lang's code often pops its return address and later jumps back
    through it (make, 1C5C: pop [5A4C] ... jmp [5A4C]). So each function
    gets cont, the address its caller waits for, and an indirect jump to
    it returns instead of starting a nested call.
    """

    call_falls_through = True

    def __init__(self, code, insns, trace=(), stops=()):
        super().__init__(code, insns, trace, stops)
        self.entries, self.bodies = self.find_routines()
        self.sig = regsig.Signatures(self)
        self.owner = {}
        for e in sorted(self.entries):
            for a in self.bodies[e]:
                if a in self.entries:
                    self.owner[a] = a
                else:
                    self.owner.setdefault(a, e)

    def succ(self, ins):
        m, ops = ins.mnem, ins.ops
        if m == "ret":
            return []
        if m == "jmp":
            o = ops[0]
            return [o[1]] if o[0] == "rel" and self.is_engine(o[1]) else []
        if m in x86.JCC or m in ("loop", "jcxz"):
            return [ops[0][1], ins.next]
        return [ins.next]

    def body_of(self, e, entries):
        seen, todo = set(), [e]
        while todo:
            a = todo.pop()
            if a in seen or (a in entries and a != e):
                continue
            if a not in self.insns:
                raise LiftError(f"flow from routine {e:04X} leaves the engine at {a:04X}")
            seen.add(a)
            todo.extend(self.succ(self.insns[a]))
        return seen

    def find_routines(self):
        entries = set()
        for ins in self.insns.values():
            if ins.mnem == "call" and ins.ops[0][0] == "rel" and self.is_engine(ins.ops[0][1]):
                entries.add(ins.ops[0][1])
        while True:
            bodies = {e: self.body_of(e, entries) for e in entries}
            covered = set().union(*bodies.values())
            rest = sorted(set(self.insns) - covered)
            if not rest:
                return entries, bodies
            entries.add(rest[0])

    def fn(self, e):
        # Inside a lifted routine that is also rewritten by hand, calls to
        # the others go to their lifted versions too, so that the lifted
        # version stays the original.
        if e in HANDWRITTEN and getattr(self, "entry", None) in HANDWRITTEN \
                and getattr(self, "lifting", False):
            return f"f_{e:04X}_lifted"
        return f"f_{e:04X}"

    # A clean routine (see tools/regsig.py) passes only the registers and
    # flags it touches; the others pass all of them.
    def regs(self, e):
        return self.sig.touched[e] if e in self.sig.clean else regsig.ALL

    @staticmethod
    def copy(regs, to_r):
        order = [x for x in regsig.REGS + regsig.FLAGS if x in regs]
        if set(order) == regsig.ALL:
            return "SAVE;" if to_r else "LOAD;"
        return " ".join(f"r->{x} = {x};" if to_r else f"{x} = r->{x};" for x in order)

    def save(self):
        return self.copy(self.regs(self.entry), True)

    def ret(self):
        return f"{{ uint16_t t_ = RW(sp); sp += 2; {self.save()} return t_; }}"

    def goto(self, a):
        if a in self.body:
            return f"goto L_{a:04X};"
        if a in self.entries:
            return f"{{ {self.save()} return {self.fn(a)}(r, 0, cont); }}"
        raise LiftError(f"jump to {a:04X} outside routine {self.entry:04X}")

    def fallthrough(self, ins):
        self.emit(f"/* -> */ {self.goto(ins.next)}" if ins.next != self.following
                  else "")

    def indirect_jump(self, target):
        stop = ""
        if HANDWRITTEN.get(self.entry, ("", ""))[1] == "jump":
            stop = "if (cont == HAND_STOP) { return HAND_JUMP | t_; } "
        return (f"{{ uint16_t t_ = {target}; SAVE; {stop}"
                f"if (t_ == cont) {{ return t_; }} return enter(t_, r, cont); }}")

    def direct_call(self, t, nxt):
        if t in self.sig.clean:
            # A clean routine always returns to its caller.
            g = self.sig.touched[t]
            return (f"PUSH(0x{nxt:04X}); {self.copy(g, True)} "
                    f"if ({self.fn(t)}(r, 0, 0x{nxt:04X}) != 0x{nxt:04X}) "
                    f"{{ psion_fault(0x{nxt:04X}, \"clean routine returned elsewhere\"); }} "
                    f"{self.copy(g, False)}")
        return (f"PUSH(0x{nxt:04X}); SAVE; {{ uint32_t res_ = {self.fn(t)}(r, 0, 0x{nxt:04X}); "
                f"CONTINUE(res_, 0x{nxt:04X}); }}")

    def indirect_call(self, target, nxt):
        return (f"{{ uint16_t t_ = {target}; PUSH(0x{nxt:04X}); SAVE; "
                f"uint32_t res_ = enter(t_, r, 0x{nxt:04X}); CONTINUE(res_, 0x{nxt:04X}); }}")

    def run(self):
        self.functions = []
        self.lifting = True
        for e in sorted(self.entries):
            self.entry, self.body = e, self.bodies[e]
            addrs = sorted(self.body)
            self.out = []
            for idx, a in enumerate(addrs):
                ins = self.insns[a]
                self.following = addrs[idx + 1] if idx + 1 < len(addrs) else None
                self.emit(f"L_{a:04X}: /* {ins.text()} */")
                if a in self.stops:
                    bit = sorted(self.stops).index(a)
                    self.emit(f"if (stops_ & (1u << {bit})) {{ SAVE; return STOPPED | 0x{a:04X}; }}")
                    self.emit(f"B_{a:04X}:")
                if a in self.trace:
                    self.emit("#ifdef PSION_TRACE")
                    if a in HANDWRITTEN:
                        # Not in the check's two runs (see the wrapper).
                        self.emit("#ifdef PSION_CHECK_HANDWRITTEN")
                        self.emit("if (!reference_ && !hand_)")
                        self.emit("#endif")
                    self.emit(f"{{ SAVE; psion_trace(0x{a:04X}, r); LOAD; }}")
                    self.emit("#endif")
                try:
                    self.lift(ins)
                except LiftError as ex:
                    raise LiftError(f"{a:04X} {ins.text()}: {ex}") from None
            owned = [a for a in addrs if self.owner[a] == e and a != e]
            resume = [a for a in addrs if a in self.stops and self.owner[a] == e]
            self.functions.append((e, addrs, owned, resume, self.out))
        self.lifting = False
        self.entry = None
        return sorted(self.insns)


FUNC_HEADER = """\
/* Richard Lang's chess engine of Psion Chess 2.13 (1985), translated to C.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Generated by tools/lift.py from Chess2.ovl (code segment 0259);
 * do not edit. Each routine of Lang's code is a C function f_xxxx (its
 * entry at 0259:xxxx); each label L_xxxx in it is the instruction at
 * 0259:xxxx, whose assembly is given in the comment. A function returns
 * the address its ret popped from the emulated stack (or an indirect
 * jump went to), or STOPPED | the address of a stop point; cont is the
 * address its caller goes on from. The code runs on the machine model in
 * machine/; it calls out only through psion_host_call() (see
 * psion_engine.h).
 */
#include "psion_engine.h"

#define RB(a) psion_rb(a)
#define RW(a) psion_rw(a)
#define WB(a, v) psion_wb((a), (uint8_t)(v))
#define WW(a, v) psion_ww((a), (uint16_t)(v))
#define PUSH(v) do { sp -= 2; WW(sp, (v)); } while (0)
#define SAVE do { r->ax = ax; r->bx = bx; r->cx = cx; r->dx = dx; \\
    r->si = si; r->di = di; r->bp = bp; r->sp = sp; r->cf = cf; \\
    r->zf = zf; r->sf = sf; r->pf = pf; r->df = df; } while (0)
#define LOAD do { ax = r->ax; bx = r->bx; cx = r->cx; dx = r->dx; \\
    si = r->si; di = r->di; bp = r->bp; sp = r->sp; cf = r->cf; \\
    zf = r->zf; sf = r->sf; pf = r->pf; df = r->df; } while (0)
#define REGS uint16_t ax, bx, cx, dx, si, di, bp, sp; unsigned cf, zf, sf, pf, df
#define RET do { uint16_t t_ = RW(sp); sp += 2; SAVE; return t_; } while (0)
/* After a call: go on if the callee returned to this call's continuation,
 * else pass the result up. */
#define CONTINUE(res, nxt) do { if ((res) != (nxt)) { return (res); } LOAD; } while (0)
#define STOPPED 0x10000u
#define RESUME 0x10000u
#include "psion_stops.h"

#ifdef PSION_CHECK_HANDWRITTEN
static unsigned long host_calls_;
#define HOST_NOTE (host_calls_++)
#else
#define HOST_NOTE ((void)0)
#endif
#define HOST(a) do { SAVE; HOST_NOTE; if (!psion_host_call((a), r)) { \\
    psion_fault((a), "unknown host address"); } LOAD; } while (0)

/* Which lifted functions run (the harness's build): their entries are
 * counted, and written at exit to the file $PSION_LIFTED_COVERAGE names
 * (each line: the entry, "lifted" for the lifted body of a routine
 * rewritten by hand, and the count). */
#if defined(PSION_ACCESS) && !defined(PSION_CHECK_HANDWRITTEN)
#include <stdio.h>
#include <stdlib.h>
static unsigned long lifted_hits_[2][0x10000];
static void lifted_dump_(void)
{
    const char *path = getenv("PSION_LIFTED_COVERAGE");
    FILE *f = path ? fopen(path, "w") : NULL;
    if (!f)
        return;
    for (int k = 0; k < 2; k++)
        for (unsigned e = 0; e < 0x10000; e++)
            if (lifted_hits_[k][e])
                fprintf(f, "%04X %s %lu\\n", e, k ? "lifted" : "only", lifted_hits_[k][e]);
    fclose(f);
}
static int lifted_reg_;
#define LIFTED_HIT(e, k) do { if (!lifted_reg_) { lifted_reg_ = 1; \\
    atexit(lifted_dump_); } lifted_hits_[k][e]++; } while (0)
#else
#define LIFTED_HIT(e, k) ((void)0)
#endif

/* The stop points of the innermost psion_engine_run() (the adapter can
 * call the engine from a host call). */
static uint32_t stops_;
static uint32_t enter(uint16_t ip, struct psion_regs *r, uint16_t cont);

#include "handwritten.h"

/* A call of a routine rewritten by hand from lifted code: its return
 * address is taken off the machine stack, and given back where the
 * function returns HAND_RET (handwritten.h). */
static uint32_t call_hand(uint32_t (*f)(struct psion_regs *), struct psion_regs *r)
{
    uint16_t ret = psion_rw(r->sp);
    r->sp = (uint16_t)(r->sp + 2);
    uint32_t res = f(r);
    return res == HAND_RET ? ret : res;
}

#ifdef PSION_ACCESS
int psion_lifted_only;
#endif

#ifdef PSION_CHECK_HANDWRITTEN
#include <stdio.h>
#include <string.h>

#ifndef PSION_ACCESS
#error "the check of the hand-written routines needs -DPSION_ACCESS"
#endif

/* How each byte was first accessed in a run (1 read, 2 written), so that
 * the check compares which bytes the two versions read before writing
 * them (the inputs that the validation compares), not only what they
 * leave. The bytes a run touches are listed (touched_, ntouched_) with
 * their values before the run (orig_), so that the check need only
 * look at those. */
static uint8_t access_[65536], orig_[65536];
static uint16_t touched_[2 * 65536];
static uint32_t ntouched_;
static int recording_;
void psion_access(uint16_t a, int write)
{
    if (recording_ && !access_[a]) {
        access_[a] = write ? 2 : 1;
        orig_[a] = psion_mem[a];
        touched_[ntouched_++] = a;
    }
}

static int reference_, hand_;

/* Runs the lifted routine and the hand-written one from the same state,
 * and stops the program if they leave different memory or registers, or
 * read different bytes before writing them. Only the bytes that either
 * run touched can differ, and the engine touches memory only through
 * psion_rb() and the like (but for the host calls, which the checked
 * routines do not make). */
static uint32_t check_handwritten(uint16_t entry,
        uint32_t (*lifted)(struct psion_regs *, uint32_t, uint16_t),
        uint32_t (*hand)(struct psion_regs *), struct psion_regs *r,
        uint16_t cont, int pops_ret, unsigned outs)
{
    static uint8_t after[65536], accessed[65536];
    static unsigned long calls;
    struct psion_regs r0 = *r, r1;
    unsigned long hosts = host_calls_;
    ntouched_ = 0;
#ifdef PSION_WATCH
    psion_watch_save();
#endif
    recording_ = 1;
    reference_ = 1;
    if (pops_ret == 2) {
        /* Called from hand-written code (psion_call): no return address
         * on the stack; the lifted run gets one, to return to. */
        r->sp = (uint16_t)(r->sp - 2);
        psion_ww(r->sp, cont);
    }
    uint32_t a = lifted(r, 0, cont);
    if (pops_ret == 2 && a == cont)
        a = HAND_RET;
    reference_ = 0;
    recording_ = 0;
#ifdef PSION_WATCH
    psion_watch_restore();
#endif
    r1 = *r;
    /* What the lifted run left, and the memory as it was. */
    uint32_t n1 = ntouched_;
    for (uint32_t i = 0; i < n1; i++) {
        uint16_t x = touched_[i];
        accessed[x] = access_[x];
        access_[x] = 0;
        after[x] = psion_mem[x];
        psion_mem[x] = orig_[x];
    }
    *r = r0;
    recording_ = 1;
    hand_ = 1;
    uint32_t b = pops_ret == 1 ? call_hand(hand, r) : hand(r);
    hand_ = 0;
    recording_ = 0;
    calls++;
    /* The stack from the return address down is left out: the
     * hand-written code takes the return address off first and pushes
     * none for its own calls, so what the routine leaves there differs
     * (and is dead after it returns). */
    if (host_calls_ != hosts)
        psion_fault(entry, "host call in a checked routine");
    int bad = a != b;
    unsigned bit = 1;
#define CMP(f) if ((outs & bit) && r1.f != r->f) { fprintf(stderr, "  %s: lifted %04X, by hand %04X\\n", \\
        #f, (unsigned)r1.f, (unsigned)r->f); bad = 1; } bit <<= 1;
    CMP(ax) CMP(bx) CMP(cx) CMP(dx) CMP(si) CMP(di) CMP(bp) CMP(sp)
    CMP(cf) CMP(zf) CMP(sf) CMP(pf) CMP(df)
#undef CMP
    /* The bytes touched by the hand-written run only: the lifted run
     * left them as they were. */
    for (uint32_t i = n1; i < ntouched_; i++) {
        uint16_t x = touched_[i];
        if (!accessed[x])
            after[x] = orig_[x];
    }
    for (uint32_t i = 0; i < ntouched_; i++) {
        uint16_t x = touched_[i];
        if (i >= n1 && accessed[x])
            continue;                   /* touched by both: seen */
        if ((uint16_t)(r0.sp + 1 - x) < 0x302)
            continue;                   /* the dead stack: the return
                                         * address and below */
        if (after[x] != psion_mem[x]) {
            if (bad < 20)
                fprintf(stderr, "  DS:%04X: lifted %02X, by hand %02X\\n", x, after[x], psion_mem[x]);
            bad++;
        }
        if (accessed[x] != access_[x]) {
            if (bad < 20)
                fprintf(stderr, "  DS:%04X: first %s by the lifted code, %s by hand\\n", x,
                        accessed[x] == 1 ? "read" : accessed[x] == 2 ? "written" : "not accessed",
                        access_[x] == 1 ? "read" : access_[x] == 2 ? "written" : "not accessed");
            bad++;
        }
    }
    for (uint32_t i = 0; i < ntouched_; i++) {
        uint16_t x = touched_[i];
        access_[x] = 0;
        accessed[x] = 0;
    }
    ntouched_ = 0;
    if (bad || a != b) {
        fprintf(stderr, "routine %04X differs at call %lu (returns %04X, %04X)\\n",
                entry, calls, (unsigned)a, (unsigned)b);
        psion_fault(entry, "hand-written routine differs from the lifted one");
    }
    return b;
}
#endif
"""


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
    ap.add_argument("--flat", action="store_true",
                    help="one function with a label per instruction and a "
                    "dispatch switch for returns (the first version)")
    args = ap.parse_args()
    code = codemap.load()
    cov = codemap.load_cov(args.cov)
    (insns, *_), _ = codemap.trace_full(code, cov, codemap.load_data())
    eng = {a: i for a, i in insns.items() if codemap.region(a) == "engine"}
    trace = [int(x, 16) for x in args.trace.split(",") if x]
    stops = [int(x, 16) for x in args.stops.split(",") if x]
    if not args.flat:
        write_functions(FuncLifter(code, eng, trace, stops), args.o)
    else:
        write_flat(Lifter(code, eng, trace, stops), args.o, stops)
    write_stops(args.stops_header, stops)


def write_functions(lifter, path):
    addrs = lifter.run()
    with open(path, "w") as f:
        f.write(FUNC_HEADER)
        for e, *_ in lifter.functions:
            f.write(f"static uint32_t {lifter.fn(e)}(struct psion_regs *r, uint32_t at, uint16_t cont);\n")
            if e in HANDWRITTEN:
                f.write(f"static uint32_t {lifter.fn(e)}_lifted(struct psion_regs *r, uint32_t at, uint16_t cont);\n")
        for e, body, owned, resume, out in lifter.functions:
            regs = lifter.regs(e)
            r16 = [x for x in regsig.REGS if x in regs]
            fl = [x for x in regsig.FLAGS if x in regs]
            lines = lifter.sig.comment(e)
            f.write("\n/* " + "\n * ".join(lines) + " */")
            name = lifter.fn(e) + ("_lifted" if e in HANDWRITTEN else "")
            f.write(f"\nstatic uint32_t {name}(struct psion_regs *r, uint32_t at, uint16_t cont)\n{{\n")
            f.write(f"    LIFTED_HIT(0x{e:04X}, {1 if e in HANDWRITTEN else 0});\n")
            if set(regs) == regsig.ALL:
                f.write("    REGS;\n    LOAD;\n")
            else:
                f.write(f"    uint16_t {', '.join(r16)};\n")
                if fl:
                    f.write(f"    unsigned {', '.join(fl)};\n")
                f.write(f"    {lifter.copy(regs, False)}\n")
            if owned or resume:
                f.write("    switch (at) {\n    case 0: break;\n")
                for a in owned:
                    f.write(f"    case 0x{a:04X}: goto L_{a:04X};\n")
                for a in resume:
                    f.write(f"    case RESUME | 0x{a:04X}: goto B_{a:04X};\n")
                f.write("    default: psion_fault((uint16_t)at, \"bad entry\");\n    }\n")
            else:
                f.write("    (void)at;\n")
            if body[0] != e:
                f.write(f"    goto L_{e:04X};\n")
            for line in out:
                if line:
                    ind = "" if line.startswith(("L_", "B_", "#")) else "    "
                    f.write(ind + line + "\n")
            f.write("}\n")
        for e in sorted(HANDWRITTEN):
            fn = lifter.fn(e)
            cfn, kind, *outs = HANDWRITTEN[e]
            mask = reg_mask(outs[0] if outs else None)
            f.write(f"\n/* Routine {e:04X}, rewritten by hand: {cfn}(). */\n"
                    f"static uint32_t {fn}(struct psion_regs *r, uint32_t at, uint16_t cont)\n{{\n"
                    f"    if (at)\n        return {fn}_lifted(r, at, cont);\n"
                    "#ifdef PSION_CHECK_HANDWRITTEN\n"
                    f"    if (reference_)\n        return {fn}_lifted(r, 0, cont);\n"
                    "#elif defined(PSION_ACCESS)\n"
                    f"    if (psion_lifted_only)\n        return {fn}_lifted(r, 0, cont);\n"
                    "#endif\n")
            if e in lifter.trace:
                # The hook at the routine's entry, for the hand-written
                # version (the lifted body has its own): once per call, so
                # not in the check's two runs (it reaches the adapter,
                # which may run the clock).
                f.write("#ifdef PSION_TRACE\n"
                        "#ifdef PSION_CHECK_HANDWRITTEN\n"
                        "    if (!hand_)\n"
                        "#endif\n"
                        f"        psion_trace(0x{e:04X}, r);\n"
                        "#endif\n")
            if kind == "ret":
                f.write("#ifdef PSION_CHECK_HANDWRITTEN\n"
                        f"    if (hand_)\n        return call_hand({cfn}, r);\n"
                        f"    return check_handwritten(0x{e:04X}, {fn}_lifted, {cfn}, r, cont, 1, 0x{mask:X});\n"
                        "#else\n    (void)cont;\n"
                        f"    return call_hand({cfn}, r);\n#endif\n}}\n")
            elif kind == "search":
                # Not checked call by call (its calls reach the clock and
                # the keyboard): tests/handdiff.sh compares whole searches.
                # A non-local exit returns HAND_JUMP | target.
                f.write(f"    uint32_t res = call_hand({cfn}, r);\n"
                        "    if (res & HAND_JUMP) {\n"
                        "        uint16_t t = (uint16_t)res;\n"
                        "        if (t == cont)\n            return t;\n"
                        "        return enter(t, r, cont);\n    }\n"
                        "    return res;\n}\n")
            else:
                f.write("#ifdef PSION_CHECK_HANDWRITTEN\n"
                        f"    uint32_t res = hand_ ? {cfn}(r)\n"
                        f"        : check_handwritten(0x{e:04X}, {fn}_lifted, {cfn}, r, HAND_STOP, 0, 0x{mask:X});\n"
                        "#else\n"
                        f"    uint32_t res = {cfn}(r);\n#endif\n"
                        "    if (res & HAND_JUMP) {\n"
                        "        uint16_t t = (uint16_t)res;\n"
                        "        if (t == cont)\n            return t;\n"
                        "        return enter(t, r, cont);\n    }\n"
                        "    return res;\n}\n")
        f.write("\n/* Start the code at ip: in the routine that owns it, or a host call\n"
                " * (a stub) followed by a return. */\n"
                "static uint32_t enter(uint16_t ip, struct psion_regs *r, uint16_t cont)\n{\n"
                "    switch (ip) {\n")
        for a in addrs:
            o = lifter.owner[a]
            f.write(f"    case 0x{a:04X}: return {lifter.fn(o)}(r, {0 if o == a else f'0x{a:04X}'}, cont);\n")
        f.write("    }\n"
                "    if (!psion_host_call(ip, r))\n"
                "        psion_fault(ip, \"unknown host address\");\n"
                "    uint16_t t = psion_rw(r->sp);\n    r->sp += 2;\n    return t;\n}\n\n")
        f.write("static uint16_t run(uint16_t entry, uint32_t stops, int call, struct psion_regs *r)\n"
                "{\n    uint32_t res, outer = stops_;\n    stops_ = stops;\n"
                f"    if (call) {{\n        r->sp -= 2;\n        psion_ww(r->sp, 0x{SENTINEL:04X});\n    }}\n"
                "    /* Going on from a stop point: past its own check. */\n"
                "    switch (entry) {\n")
        for a in sorted(lifter.stops):
            f.write(f"    case 0x{a:04X}: res = {lifter.fn(lifter.owner[a])}(r, RESUME | 0x{a:04X}, 0); break;\n")
        f.write("    default: res = enter(entry, r, 0);\n    }\n"
                "    /* A stop, or an address that no caller went on from. */\n"
                "    for (;;) {\n"
                "        if (res & STOPPED) {\n            stops_ = outer;\n            return (uint16_t)res;\n        }\n"
                f"        if (res == 0x{SENTINEL:04X}) {{\n            stops_ = outer;\n            return 0;\n        }}\n"
                "        res = enter((uint16_t)res, r, 0);\n    }\n}\n\n")
        # A call from hand-written code: a routine rewritten by hand is
        # called directly, without a return address on the machine stack
        # (with its hook and, in the check build, its check); another is
        # entered in the lifted code with ret pushed.
        f.write("uint32_t psion_call(uint16_t entry, uint16_t ret, struct psion_regs *r)\n{\n"
                "#ifdef PSION_CHECK_HANDWRITTEN\n"
                "    if (!reference_) {\n"
                "#elif defined(PSION_ACCESS)\n"
                "    if (!psion_lifted_only) {\n"
                "#else\n    {\n#endif\n"
                "        switch (entry) {\n")
        for e in sorted(HANDWRITTEN):
            cfn, kind, *outs = HANDWRITTEN[e]
            mask = reg_mask(outs[0] if outs else None)
            if kind == "jump":
                continue
            fn = lifter.fn(e)
            f.write(f"        case 0x{e:04X}:\n")
            if e in lifter.trace:
                f.write("#ifdef PSION_TRACE\n#ifdef PSION_CHECK_HANDWRITTEN\n"
                        "            if (!hand_)\n#endif\n"
                        f"                psion_trace(0x{e:04X}, r);\n#endif\n")
            if kind == "ret":
                f.write("#ifdef PSION_CHECK_HANDWRITTEN\n"
                        f"            if (!hand_)\n"
                        f"                return check_handwritten(0x{e:04X}, {fn}_lifted, {cfn}, r, ret, 2, 0x{mask:X});\n"
                        "#endif\n")
            f.write(f"            return {cfn}(r);\n")
        f.write("        }\n    }\n"
                "    r->sp = (uint16_t)(r->sp - 2);\n    psion_ww(r->sp, ret);\n"
                "    uint32_t res = enter(entry, r, ret);\n"
                "    return res == ret ? HAND_RET : res;\n}\n\n")
        f.write("void psion_lifted_call(uint16_t entry, uint16_t ret, struct psion_regs *r)\n"
                "{\n    if (psion_call(entry, ret, r) != HAND_RET)\n"
                "        psion_fault(entry, \"routine called from hand-written code returned elsewhere\");\n}\n\n")
        f.write("uint32_t psion_lifted_call_res(uint16_t entry, uint16_t ret, struct psion_regs *r)\n"
                "{\n    uint32_t res = psion_call(entry, ret, r);\n"
                "    return res == HAND_RET ? ret : res;\n}\n\n")
        f.write("void psion_engine_call(uint16_t entry, struct psion_regs *r)\n"
                "{\n    run(entry, 0, 1, r);\n}\n\n"
                "uint16_t psion_engine_run(uint16_t entry, uint32_t stops, struct psion_regs *r)\n"
                "{\n    return run(entry, stops, 0, r);\n}\n")
    n = len(lifter.functions)
    dup = sum(len(b) for _, b, *_ in lifter.functions) - len(addrs)
    print(f"{len(addrs)} instructions in {n} routines ({dup} lifted more than once) -> {path}")


def write_flat(lifter, path, stops):
    addrs = lifter.run()
    with open(path, "w") as f:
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
    print(f"{len(addrs)} instructions -> {path}")


def write_stops(path, stops):
    with open(path, "w") as f:
        f.write("/* Stop points of psion_engine_run(), generated by tools/lift.py.\n"
                " * Each is an instruction in Lang's game loop (see docs/harness.md). */\n"
                "#ifndef PSION_STOPS_H\n#define PSION_STOPS_H\n\n")
        for bit, a in enumerate(sorted(stops)):
            f.write(f"#define PSION_STOP_{a:04X} (1u << {bit})\n")
        f.write("\n#endif\n")


if __name__ == "__main__":
    main()
