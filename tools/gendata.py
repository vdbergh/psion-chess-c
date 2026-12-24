#!/usr/bin/env python3
"""Generate the data the port needs from Psion's files, so that the
programs need none of them at run time.

    tools/gendata.py

Writes:

  psion_engine/data.c, data.h  Lang's engine data: his constant tables
                       from Chess2.ovl's data segment (the search's, the
                       board's, the pieces', the evaluation's, the opening
                       book), as named arrays (TABLES below). The engine
                       needs nothing else of Psion's files (see docs/uci.md).

Psion's files are looked up as by tools/extract.py ($PSION_DIR, or
psion-uci's data directory next to this repository) and checked against
their SHA-256.
"""
import hashlib
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(here)

CHESS2_SHA = "37b735722a51b54ac2201a4e2d7f18addc1ca7591399fe82d7298b60e5e27950"
CHESS2_HEADER = 0x200
DATA_IMAGE_OFFSET = 0x9B80   # see tools/extract.py


def find(name):
    dirs = [os.environ["PSION_DIR"]] if os.environ.get("PSION_DIR") else []
    dirs.append(os.path.join(root, "..", "PSION", "psion-uci", "data"))
    for d in dirs:
        if os.path.isdir(d):
            for n in os.listdir(d):
                if n.lower() == name.lower():
                    return os.path.join(d, n)
    sys.exit(f"{name} not found (set PSION_DIR)")


def read(name, sha):
    path = find(name)
    data = open(path, "rb").read()
    if hashlib.sha256(data).hexdigest() != sha:
        sys.exit(f"{path}: wrong SHA-256")
    return data


def c_bytes(data, indent="    "):
    lines = []
    for i in range(0, len(data), 16):
        lines.append(indent + ", ".join(f"0x{b:02X}" for b in data[i:i + 16]) + ",")
    return "\n".join(lines)


# Lang's tables, each a named array of the bytes of the data segment from
# `lo` to `hi` (inclusive), and the names of the places in it, as indices.
# Where Lang's layout interleaves or overlaps tables, they stay one array
# (or share bytes, copied into both). The comments are the names' docs.
TABLES = [
    ("search", 0x0408, 0x0473,
     "the search's: the depth budgets, the plies' routines and the levels'\n"
     " * times, interleaved in Lang's layout", [
        ("STEP_BUDGET", 0x0408, "the depth budget for each step"),
        ("STEP_PLIES", 0x0416, "the plies' routines: words around the row of 10h bytes\n"
                               "   for the step's low bits (ply_schedule())"),
        ("LEVEL_TIMES", 0x0417, "each level's time per move"),
    ]),
    ("lines", 0x046E, 0x064B,
     "by the difference of two squares (-EEh to EEh, a byte each), the step\n"
     " * from one to the other and the kinds of pieces that move so: index\n"
     " * DATA_LINE_STEP + difference (its first 6 bytes are also the search's\n"
     " * last)", [
        ("LINE_STEP", 0x055C, "the step"),
        ("LINE_KINDS", 0x055D, "the kinds"),
    ]),
    ("file_bits", 0x065C, 0x0663, "the files' bits", [("FILE_BIT", 0x065C, "")]),
    ("king_escapes", 0x067A, 0x0681, "the king's steps, for a reply",
     [("KING_ESCAPES", 0x067A, "")]),
    ("exchanges", 0x06EC, 0x06FA,
     "3 bytes a row: attack counts, what the least piece among them counts,\n"
     " * its value", [("EXCHANGES", 0x06EC, "")]),
    ("steps", 0x070A, 0x072D,
     "the steps of the pieces: the pinned sliders' (from the pins' rows), the\n"
     " * generator's (the queen's from the bishop's or the rook's on), the\n"
     " * knight's and the king's", [
        ("BISHOP_STEPS", 0x0717, ""),
        ("QUEEN_STEPS", 0x0719, ""),
        ("ROOK_STEPS", 0x071B, ""),
        ("KNIGHT_STEPS", 0x071E, ""),
        ("KING_STEPS", 0x0726, ""),
    ]),
    ("back_ranks", 0x072E, 0x073D, "the start position's back ranks", [
        ("BACK_RANK_BLACK", 0x072E, ""),
        ("BACK_RANK_WHITE", 0x0736, ""),
    ]),
    ("pieces", 0x073E, 0x082D,
     "8 bytes a piece code (AND B8h), interleaved: the pieces' rows and the\n"
     " * pins' rows", [
        ("PIECES", 0x073E, "the evaluation's handler, the generator's, the kind and\n"
                           "   the values' table"),
        ("PINS", 0x077E, "the side's sliders' table, the steps (for the sliders\n"
                         "   and the knight an index in data_steps; Lang's has\n"
                         "   its address), the pin's handler, the weight"),
    ]),
    ("piece_values", 0x082E, 0x0833, "the pieces' values after the knight's",
     [("PIECE_VALUES", 0x082E, "")]),
    ("storms", 0x0834, 0x0845, "the pawn storms, by black's wing", [
        ("STORM_QUEENSIDE", 0x0834, ""),
        ("STORM_KINGSIDE", 0x083D, ""),
    ]),
    ("material", 0x0846, 0x084B, "the material by kind", [("MATERIAL", 0x0846, "")]),
    ("centre_pawns", 0x084C, 0x0861, "the centre pawns' corrections",
     [("CENTRE_PAWNS", 0x084C, "")]),
    ("corners", 0x0862, 0x0875,
     "the bishop and knight ending: pairs of squares, by the bishop's\n"
     " * colour, and the values by the edges", [
        ("CORNERS_A", 0x0862, ""),
        ("CORNERS_B", 0x0867, ""),
        ("CORNER_EDGE", 0x086C, ""),
        ("CORNER_EDGE_2", 0x0873, ""),
    ]),
    ("around", 0x0876, 0x087E, "the steps around a square", [("AROUND", 0x0876, "")]),
    ("shelters", 0x087F, 0x0898, "the pawns of the king's shelter", [
        ("SHELTER_QUEENSIDE", 0x087F, ""),
        ("SHELTER_KINGSIDE", 0x088C, ""),
    ]),
    ("rows", 0x0899, 0x0928,
     "8 values, by file or by rank: the pieces' tables, the pawns' by rank\n"
     " * by the game's phase, the kings'", [
        ("RANKS_MINOR", 0x0899, "the knights: before the ending"),
        ("FILES_MINOR", 0x08A1, ""),
        ("FILES_ROOK", 0x08A9, ""),
        ("RANKS_ROOK", 0x08B1, ""),
        ("FILES_BISHOP", 0x08B9, "the queens' too"),
        ("RANKS_BISHOP", 0x08C1, ""),
        ("RANKS_QUEEN", 0x08C9, ""),
        ("CENTRE", 0x08D1, "the ending's: the knights, the kings"),
        ("PAWNS_OPENING", 0x08D9, ""),
        ("PAWNS_MIDDLE", 0x08E1, ""),
        ("PAWNS_LATE", 0x08E9, ""),
        ("PAWNS_ENDING", 0x08F1, ""),
        ("KING_RANKS", 0x08F9, "the kings before that"),
        ("KING_FILES", 0x0901, ""),
        ("KING_RANKS_LATE", 0x0909, ""),
        ("KING_EDGE", 0x0911, "the kings without pawns"),
        ("KING_FILES_ENDING", 0x0921, ""),
    ]),
    ("files", 0x0929, 0x0958, "the pawns' values by file, and what a gap costs", [
        ("FILES_KINGSIDE", 0x0929, "by the king's wing"),
        ("FILES_QUEENSIDE", 0x0931, ""),
        ("FILES_LATE", 0x0939, ""),
        ("FILES_ENDING", 0x0941, ""),
        ("GAPS_ENDING", 0x0948, ""),
        ("GAPS", 0x0950, ""),
    ]),
    ("book", 0x095C, 0x263F, "the opening book: a tree of move words (psion_engine/book.c)",
     [("BOOK", 0x095C, "")]),
]

PIN_SLIDER, PIN_KNIGHT = 0x2993, 0x29C4

# What Lang's constant data spans in the data segment; the bytes in it that
# no table holds were Psion's interface's.
SEGMENT_LO, SEGMENT_HI = 0x0360, 0x263F


def write_map(image):
    """docs/data-tables.md: where each table and name was in the segment."""
    one = lambda s: " ".join(l.strip(" *") for l in s.split("\n")).strip()
    out = ["""# Lang's tables in his data segment

Generated by `tools/gendata.py`; do not edit. `psion_engine/data.c` holds
Richard Lang's constant tables as named arrays, and `psion_engine/data.h`
names the places in them as indices. This file gives, for each, where it
was in his data segment (`DS:`, the offsets of `Chess2.ovl`'s data
segment, as in [porting/addresses.md](porting/addresses.md)).

## The tables

| Array | DS | Bytes | Contents |
|---|---|---|---|
"""]
    for name, lo, hi, doc, _ in TABLES:
        out.append(f"| `data_{name}` | {lo:04X}..{hi:04X} | {hi - lo + 1} | {one(doc)} |\n")
    out.append("""
## The names

| Name | DS | Index in |
|---|---|---|
""")
    for name, lo, _, _, places in TABLES:
        for pname, at, pdoc in places:
            out.append(f"| `DATA_{pname}` | {at:04X} | `data_{name}` + {at - lo:02X}h |\n")
    covered = sorted((lo, hi) for _, lo, hi, _, _ in TABLES)
    gaps, at = [], SEGMENT_LO
    for lo, hi in covered:
        if lo > at:
            gaps.append((at, lo - 1))
        at = max(at, hi + 1)
    if at <= SEGMENT_HI:
        gaps.append((at, SEGMENT_HI))
    overlaps = [(b[0], a[1]) for a, b in zip(covered, covered[1:]) if b[0] <= a[1]]
    out.append(f"""
## Notes

- **Shared bytes:** {", ".join(f"{lo:04X}..{hi:04X}" for lo, hi in overlaps)} belong to two tables (the
  search's last bytes are the lines' first); both arrays hold them.
- **The pins' rows** (`DATA_PINS`) hold the sliders' and the knight's
  steps as an index in `data_steps`; Lang's hold their address.
- **Left out:** the bytes of {SEGMENT_LO:04X}..{SEGMENT_HI:04X} that no table holds, which the
  engine never reads: {", ".join(f"{lo:04X}..{hi:04X}" for lo, hi in gaps)}
  ({sum(hi - lo + 1 for lo, hi in gaps)} bytes). Most were Psion's interface's (its display and
  text line, its keys and set-up codes) or start-up values the engine now
  sets itself.
""")
    with open(os.path.join(root, "docs", "data-tables.md"), "w") as f:
        f.write("".join(out))

HEADER = """/* Richard Lang's chess engine of Psion Chess 2.13 (1985): {what}.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Generated by tools/gendata.py from Chess2.ovl; do not edit. Lang's
 * constant tables as named arrays; the DATA_ names (data.h) are indices in
 * them. The bytes are as in the file, except that the pins' rows
 * (data_pieces from DATA_PINS) hold the sliders' and the knight's steps as
 * an index in data_steps where the file has their address. Where each
 * table and name was in Lang's data segment: docs/data-tables.md.
 */
"""


def main():
    c2 = read("Chess2.ovl", CHESS2_SHA)
    image = c2[CHESS2_HEADER + DATA_IMAGE_OFFSET:]
    ds = lambda a: image[a]
    word = lambda a: image[a] | image[a + 1] << 8

    arrays = {}
    for name, lo, hi, _, _ in TABLES:
        arrays[name] = bytearray(image[lo:hi + 1])
    # The pins' rows hold the address of the steps for the sliders and the
    # knight: here their index in data_steps.
    steps_lo, steps_hi = next((lo, hi) for n, lo, hi, _, _ in TABLES if n == "steps")
    pieces_lo = next(lo for n, lo, _, _, _ in TABLES if n == "pieces")
    for k in list(range(0x00, 0x30, 8)) + list(range(0x80, 0xB0, 8)):
        row = 0x077E + k
        if word(row + 4) in (PIN_SLIDER, PIN_KNIGHT):
            a = word(row + 2)
            if not steps_lo <= a <= steps_hi:
                sys.exit(f"pins' row {k:02X}: steps {a:04X} outside the steps")
            i = row + 2 - pieces_lo
            arrays["pieces"][i:i + 2] = bytes([(a - steps_lo) & 0xFF, (a - steps_lo) >> 8])

    with open(os.path.join(root, "psion_engine", "data.c"), "w") as f:
        f.write(HEADER.format(what="its data"))
        f.write('#include "data.h"\n')
        for name, lo, hi, _, _ in TABLES:
            if name == "pieces":
                f.write("\n/* The pins' steps as indices in data_steps. */")
            f.write(f"\nconst uint8_t data_{name}[0x{hi - lo + 1:X}] = {{\n")
            f.write(c_bytes(arrays[name]) + "\n};\n")
    with open(os.path.join(root, "psion_engine", "data.h"), "w") as f:
        f.write(HEADER.format(what="its data's tables"))
        f.write("#ifndef PSION_DATA_H\n#define PSION_DATA_H\n\n#include <stdint.h>\n")
        for name, lo, hi, doc, places in TABLES:
            f.write(f"\n/* {doc[0].upper()}{doc[1:]}. */\n")
            f.write(f"extern const uint8_t data_{name}[0x{hi - lo + 1:X}];\n")
            for pname, at, pdoc in places:
                line = f"#define DATA_{pname} 0x{at - lo:02X}"
                if not pdoc:
                    f.write(line + "\n")
                    continue
                lines = pdoc.split("\n")
                pad = " " * max(1, 36 - len(line))
                f.write(f"{line}{pad}/* {lines[0]}")
                for l in lines[1:]:
                    f.write(f"\n{' ' * 36}   {l.strip()}")
                f.write(" */\n")
        f.write("\n/* A little-endian word of a table. */\n"
                "static inline uint16_t data_word(const uint8_t *t, unsigned i)\n"
                "{\n    return (uint16_t)(t[i] | t[i + 1] << 8);\n}\n\n#endif\n")
    write_map(image)
    total = sum(hi - lo + 1 for _, lo, hi, _, _ in TABLES)
    print(f"engine data: {len(TABLES)} tables, {total} bytes")


if __name__ == "__main__":
    main()
