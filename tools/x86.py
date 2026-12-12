"""A decoder for the 8086 instruction set (no 186+ instructions).

decode(code, addr) returns an Insn. Operands are tuples:

    ('reg', size, n)        register n (0..7) of size 8 or 16
    ('sreg', n)             segment register n (es, cs, ss, ds)
    ('imm', size, value)    immediate
    ('mem', size, base, disp, seg)
                            memory; base is one of the 8 ModRM forms
                            ('bx+si', ..., 'bx') or None for a direct
                            address; seg is the segment override or None
    ('rel', target)         near branch target (absolute offset)
    ('far', seg, off)       far pointer immediate

Mnemonics follow objdump's Intel syntax where that is easy, so the two
can be compared.
"""

REG8 = ["al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"]
REG16 = ["ax", "cx", "dx", "bx", "sp", "bp", "si", "di"]
SREG = ["es", "cs", "ss", "ds"]
BASES = ["bx+si", "bx+di", "bp+si", "bp+di", "si", "di", "bp", "bx"]
ALU = ["add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"]
SHIFT = ["rol", "ror", "rcl", "rcr", "shl", "shr", "shl", "sar"]
JCC = ["jo", "jno", "jb", "jae", "je", "jne", "jbe", "ja",
       "js", "jns", "jp", "jnp", "jl", "jge", "jle", "jg"]


class DecodeError(Exception):
    pass


class Insn:
    __slots__ = ("addr", "length", "mnem", "ops", "rep", "seg", "lock")

    def __init__(self, addr):
        self.addr = addr
        self.length = 0
        self.mnem = None
        self.ops = []
        self.rep = None
        self.seg = None
        self.lock = False

    @property
    def next(self):
        return (self.addr + self.length) & 0xFFFF

    def __repr__(self):
        return f"{self.addr:04X}: {self.text()}"

    def text(self):
        s = " ".join(p for p in (("lock" if self.lock else None),
                                 self.rep, self.mnem) if p)
        if self.ops:
            s += " " + ",".join(fmt(o) for o in self.ops)
        return s


def fmt(o):
    k = o[0]
    if k == "reg":
        return (REG8 if o[1] == 8 else REG16)[o[2]]
    if k == "sreg":
        return SREG[o[1]]
    if k == "imm":
        return f"0x{o[2]:x}"
    if k == "rel":
        return f"0x{o[1]:x}"
    if k == "far":
        return f"0x{o[1]:x}:0x{o[2]:x}"
    if k == "mem":
        _, size, base, disp, seg = o
        sz = {8: "BYTE PTR ", 16: "WORD PTR ", 32: "DWORD PTR "}.get(size, "")
        pre = (seg + ":") if seg else ""
        if base is None:
            return f"{sz}{pre or 'ds:'}0x{disp:x}"
        d = ""
        if disp:
            d = f"+0x{disp:x}" if disp > 0 else f"-0x{-disp:x}"
        return f"{sz}{pre}[{base}{d}]"
    raise ValueError(o)


class _Reader:
    def __init__(self, code, addr):
        self.code = code
        self.start = addr
        self.pos = addr

    def u8(self):
        if self.pos >= len(self.code):
            raise DecodeError("past end of code")
        v = self.code[self.pos]
        self.pos += 1
        return v

    def s8(self):
        v = self.u8()
        return v - 256 if v >= 128 else v

    def u16(self):
        return self.u8() | (self.u8() << 8)

    def s16(self):
        v = self.u16()
        return v - 65536 if v >= 32768 else v


def _modrm(r, size, seg):
    """Read a ModRM byte; return (reg field, r/m operand)."""
    b = r.u8()
    mod, reg, rm = b >> 6, (b >> 3) & 7, b & 7
    if mod == 3:
        return reg, ("reg", size, rm)
    if mod == 0 and rm == 6:
        return reg, ("mem", size, None, r.u16(), seg)
    disp = 0
    if mod == 1:
        disp = r.s8()
    elif mod == 2:
        disp = r.s16()
    return reg, ("mem", size, BASES[rm], disp, seg)


def decode(code, addr):
    r = _Reader(code, addr)
    ins = Insn(addr)
    seg = None
    while True:
        op = r.u8()
        if op in (0x26, 0x2E, 0x36, 0x3E):
            seg = SREG[(op >> 3) & 3]
        elif op == 0xF0:
            ins.lock = True
        elif op in (0xF2, 0xF3):
            ins.rep = "repnz" if op == 0xF2 else "rep"
        else:
            break
    ins.seg = seg
    m = None
    ops = []

    def imm(size):
        return ("imm", size, r.u8() if size == 8 else r.u16())

    if op < 0x40 and (op & 7) < 6:
        m = ALU[op >> 3]
        k = op & 7
        if k < 4:
            size = 8 if k in (0, 2) else 16
            reg, rm = _modrm(r, size, seg)
            ops = [rm, ("reg", size, reg)] if k < 2 else [("reg", size, reg), rm]
        else:
            size = 8 if k == 4 else 16
            ops = [("reg", size, 0), imm(size)]
    elif op < 0x20 and (op & 7) in (6, 7):
        m = "push" if (op & 7) == 6 else "pop"
        ops = [("sreg", op >> 3)]
    elif op in (0x27, 0x2F, 0x37, 0x3F):
        m = {0x27: "daa", 0x2F: "das", 0x37: "aaa", 0x3F: "aas"}[op]
    elif 0x40 <= op < 0x60:
        m = ["inc", "dec", "push", "pop"][(op - 0x40) >> 3]
        ops = [("reg", 16, op & 7)]
    elif 0x70 <= op < 0x80:
        m = JCC[op & 15]
        d = r.s8()
        ops = [("rel", (r.pos + d) & 0xFFFF)]
    elif 0x80 <= op <= 0x83:
        size = 8 if op in (0x80, 0x82) else 16
        reg, rm = _modrm(r, size, seg)
        m = ALU[reg]
        if op == 0x83:
            v = r.s8() & 0xFFFF
            ops = [rm, ("imm", 16, v)]
        else:
            ops = [rm, imm(size)]
    elif op in (0x84, 0x85):
        size = 8 if op == 0x84 else 16
        reg, rm = _modrm(r, size, seg)
        m, ops = "test", [rm, ("reg", size, reg)]
    elif op in (0x86, 0x87):
        size = 8 if op == 0x86 else 16
        reg, rm = _modrm(r, size, seg)
        m, ops = "xchg", [rm, ("reg", size, reg)]
    elif 0x88 <= op <= 0x8B:
        size = 8 if op in (0x88, 0x8A) else 16
        reg, rm = _modrm(r, size, seg)
        m = "mov"
        ops = [rm, ("reg", size, reg)] if op < 0x8A else [("reg", size, reg), rm]
    elif op == 0x8C:
        reg, rm = _modrm(r, 16, seg)
        m, ops = "mov", [rm, ("sreg", reg & 3)]
    elif op == 0x8D:
        reg, rm = _modrm(r, 0, seg)
        if rm[0] != "mem":
            raise DecodeError("lea with register operand")
        m, ops = "lea", [("reg", 16, reg), rm]
    elif op == 0x8E:
        reg, rm = _modrm(r, 16, seg)
        m, ops = "mov", [("sreg", reg & 3), rm]
    elif op == 0x8F:
        reg, rm = _modrm(r, 16, seg)
        m, ops = "pop", [rm]
    elif op == 0x90:
        m = "nop"
    elif 0x91 <= op <= 0x97:
        m, ops = "xchg", [("reg", 16, op & 7), ("reg", 16, 0)]
    elif op == 0x98:
        m = "cbw"
    elif op == 0x99:
        m = "cwd"
    elif op == 0x9A:
        off = r.u16()
        s = r.u16()
        m, ops = "call", [("far", s, off)]
    elif op == 0x9B:
        m = "fwait"
    elif op == 0x9C:
        m = "pushf"
    elif op == 0x9D:
        m = "popf"
    elif op == 0x9E:
        m = "sahf"
    elif op == 0x9F:
        m = "lahf"
    elif 0xA0 <= op <= 0xA3:
        size = 8 if op in (0xA0, 0xA2) else 16
        mem = ("mem", size, None, r.u16(), seg)
        m = "mov"
        ops = [("reg", size, 0), mem] if op < 0xA2 else [mem, ("reg", size, 0)]
    elif 0xA4 <= op <= 0xAF and op not in (0xA8, 0xA9):
        size = 8 if op % 2 == 0 else 16
        m = {0xA4: "movs", 0xA6: "cmps", 0xAA: "stos", 0xAC: "lods",
             0xAE: "scas"}[op & 0xFE]
        m += "b" if size == 8 else "w"
        if ins.rep == "rep" and m[:4] in ("cmps", "scas"):
            ins.rep = "repz"
    elif op in (0xA8, 0xA9):
        size = 8 if op == 0xA8 else 16
        m, ops = "test", [("reg", size, 0), imm(size)]
    elif 0xB0 <= op < 0xC0:
        size = 8 if op < 0xB8 else 16
        m, ops = "mov", [("reg", size, op & 7), imm(size)]
    elif op in (0xC2, 0xCA):
        m, ops = ("ret" if op == 0xC2 else "retf"), [imm(16)]
    elif op in (0xC3, 0xCB):
        m = "ret" if op == 0xC3 else "retf"
    elif op in (0xC4, 0xC5):
        reg, rm = _modrm(r, 32, seg)
        if rm[0] != "mem":
            raise DecodeError("les/lds with register operand")
        m, ops = ("les" if op == 0xC4 else "lds"), [("reg", 16, reg), rm]
    elif op in (0xC6, 0xC7):
        size = 8 if op == 0xC6 else 16
        reg, rm = _modrm(r, size, seg)
        if reg != 0:
            raise DecodeError("bad C6/C7")
        m, ops = "mov", [rm, imm(size)]
    elif op == 0xCC:
        m, ops = "int3", []
    elif op == 0xCD:
        m, ops = "int", [imm(8)]
    elif op == 0xCE:
        m = "into"
    elif op == 0xCF:
        m = "iret"
    elif 0xD0 <= op <= 0xD3:
        size = 8 if op in (0xD0, 0xD2) else 16
        reg, rm = _modrm(r, size, seg)
        m = SHIFT[reg]
        cnt = ("imm", 8, 1) if op < 0xD2 else ("reg", 8, 1)
        ops = [rm, cnt]
    elif op in (0xD4, 0xD5):
        m, ops = ("aam" if op == 0xD4 else "aad"), [imm(8)]
    elif op == 0xD7:
        m = "xlat"
    elif 0xD8 <= op <= 0xDF:
        raise DecodeError("x87 instruction")
    elif 0xE0 <= op <= 0xE3:
        m = ["loopne", "loope", "loop", "jcxz"][op - 0xE0]
        d = r.s8()
        ops = [("rel", (r.pos + d) & 0xFFFF)]
    elif op in (0xE4, 0xE5):
        m, ops = "in", [("reg", 8 if op == 0xE4 else 16, 0), imm(8)]
    elif op in (0xE6, 0xE7):
        m, ops = "out", [imm(8), ("reg", 8 if op == 0xE6 else 16, 0)]
    elif op == 0xE8:
        d = r.s16()
        m, ops = "call", [("rel", (r.pos + d) & 0xFFFF)]
    elif op == 0xE9:
        d = r.s16()
        m, ops = "jmp", [("rel", (r.pos + d) & 0xFFFF)]
    elif op == 0xEA:
        off = r.u16()
        s = r.u16()
        m, ops = "jmp", [("far", s, off)]
    elif op == 0xEB:
        d = r.s8()
        m, ops = "jmp", [("rel", (r.pos + d) & 0xFFFF)]
    elif op in (0xEC, 0xED):
        m, ops = "in", [("reg", 8 if op == 0xEC else 16, 0), ("reg", 16, 2)]
    elif op in (0xEE, 0xEF):
        m, ops = "out", [("reg", 16, 2), ("reg", 8 if op == 0xEE else 16, 0)]
    elif op == 0xF4:
        m = "hlt"
    elif op == 0xF5:
        m = "cmc"
    elif op in (0xF6, 0xF7):
        size = 8 if op == 0xF6 else 16
        reg, rm = _modrm(r, size, seg)
        m = ["test", "test", "not", "neg", "mul", "imul", "div", "idiv"][reg]
        ops = [rm, imm(size)] if reg < 2 else [rm]
    elif 0xF8 <= op <= 0xFD:
        m = ["clc", "stc", "cli", "sti", "cld", "std"][op - 0xF8]
    elif op == 0xFE:
        reg, rm = _modrm(r, 8, seg)
        if reg > 1:
            raise DecodeError("bad FE")
        m, ops = ["inc", "dec"][reg], [rm]
    elif op == 0xFF:
        reg, rm = _modrm(r, 16, seg)
        if reg == 7:
            raise DecodeError("bad FF")
        m = ["inc", "dec", "call", "call", "jmp", "jmp", "push"][reg]
        if reg in (3, 5):
            if rm[0] != "mem":
                raise DecodeError("far indirect with register")
            rm = ("mem", 32) + rm[2:]
            m += "f"   # callf / jmpf
        ops = [rm]
    else:
        raise DecodeError(f"undefined opcode {op:02X}")
    ins.mnem = m
    ins.ops = ops
    ins.length = r.pos - addr
    return ins


# Control flow classification.

def flow(ins):
    """Return (kind, target): kind is one of
    'seq'   falls through
    'jmp'   unconditional near jump to target (None if indirect)
    'jcc'   conditional (also loop/jcxz): target or fall through
    'call'  near call to target (None if indirect), then falls through
    'ret'   near return
    'far'   far jump/call/return, int, iret, hlt: handled separately
    """
    m = ins.mnem
    if m == "jmp":
        o = ins.ops[0]
        if o[0] == "rel":
            return "jmp", o[1]
        if o[0] == "far":
            return "far", None
        return "jmp", None
    if m in JCC or m in ("loop", "loope", "loopne", "jcxz"):
        return "jcc", ins.ops[0][1]
    if m == "call":
        o = ins.ops[0]
        if o[0] == "rel":
            return "call", o[1]
        if o[0] == "far":
            return "callfar", None
        return "call", None
    if m == "ret":
        return "ret", None
    if m in ("retf", "iret", "hlt", "jmpf"):
        return "far", None
    if m == "callf":
        return "callfar", None
    return "seq", None
