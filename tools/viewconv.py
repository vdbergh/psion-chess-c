#!/usr/bin/env python3
"""Rewrite the engine's accesses to a structure's fields as accesses through
its typed view (docs/data.md, "Order of work").

    tools/viewconv.py VIEW BASE FIELDS FILE...

VIEW is the view's expression (e.g. GAME), BASE its address (hex), FIELDS a
comma-separated list of OFFSET:NAME:SIZE (hex offset from BASE, size 1 or
2). In each FILE, calls of the accessors (RB, RW, WB, WW, get8, get16,
set8, set16) whose address is a field's (a hex constant, or a V_ name from
engine/psion_vars.h) and whose size is the field's become VIEW->NAME
(reads) or VIEW->NAME = (type)(value) (writes). Other accesses to the
fields' bytes are reported, not changed.
"""
import re
import sys

READ = {"RB": 1, "get8": 1, "RW": 2, "get16": 2}
WRITE = {"WB": 1, "set8": 1, "WW": 2, "set16": 2}
CALL = re.compile(r"\b(RB|RW|WB|WW|get8|get16|set8|set16)\(")


def names():
    v = {}
    for line in open("engine/psion_vars.h"):
        m = re.match(r"#define (V_\w+)\s+0x([0-9A-Fa-f]+)", line)
        if m:
            v[m.group(1)] = int(m.group(2), 16)
    return v


def split_args(s, i):
    """s[i] is just past '('; returns (args, index past ')')."""
    depth, start, args = 0, i, []
    while True:
        c = s[i]
        if c == "(":
            depth += 1
        elif c == ")":
            if depth == 0:
                args.append(s[start:i])
                return args, i + 1
            depth -= 1
        elif c == "," and depth == 0:
            args.append(s[start:i])
            start = i + 1
        i += 1


def main():
    view, base = sys.argv[1], int(sys.argv[2], 16)
    fields = {}
    for f in sys.argv[3].split(","):
        off, name, size = f.split(":")
        fields[base + int(off, 16)] = (name, int(size))
    lo, hi = base, max(a + s for a, (_, s) in fields.items())
    vnames = names()

    def address(expr):
        e = expr.strip()
        while e.startswith("(") and e.endswith(")"):
            e = e[1:-1].strip()
        e = re.sub(r"^\(uint16_t\)\s*", "", e)
        if re.fullmatch(r"0x[0-9A-Fa-f]+", e):
            return int(e, 16)
        return vnames.get(e)

    report = []

    def conv(s, fname):
        out, i = [], 0
        while True:
            m = CALL.search(s, i)
            if not m:
                out.append(s[i:])
                return "".join(out)
            name = m.group(1)
            args, end = split_args(s, m.end())
            args = [conv(a, fname) for a in args]
            a = address(args[0])
            size = READ.get(name) or WRITE.get(name)
            out.append(s[i:m.start()])
            if a in fields and fields[a][1] == size:
                field = fields[a][0]
                if name in READ and len(args) == 1:
                    out.append("%s->%s" % (view, field))
                elif name in WRITE and len(args) == 2:
                    t = "uint8_t" if size == 1 else "uint16_t"
                    out.append("%s->%s = (%s)(%s)" % (view, field, t,
                                                      args[1].strip()))
                else:
                    out.append(s[m.start():end])
            else:
                if a is not None and lo <= a < hi:
                    report.append("%s: %s(%s) not converted" %
                                  (fname, name, ", ".join(args)))
                out.append("%s(%s)" % (name, ",".join(args)))
            i = end

    for fname in sys.argv[4:]:
        s = open(fname).read()
        t = conv(s, fname)
        if t != s:
            open(fname, "w").write(t)
    for r in report:
        print(r)


if __name__ == "__main__":
    main()
