#!/usr/bin/env python3
"""Compare the port with psion-uci on "go depth" searches.

    tests/compare_depth.py PSION_UCI PORT [--depth N]

Runs the same positions through both, one engine at a time, and compares
the info lines of the completed iterations (depth up to N: depth, score
and PV). Not the nodes: psion-uci counts them when it sends a line, once
per emulated millisecond, not when Psion found it (several lines can
show the same count), so its counts depend on the timing. Not the
bestmove either: MOVE-NOW comes when psion-uci sees the depth reached,
which may be after the next iteration has found another move.
tests/validate_uci.py compares the searches make by make.
"""
import argparse
import subprocess

POSITIONS = [
    "position startpos moves a2a4 h7h5",
    "position startpos moves b2b4 e7e5 c1b2 d7d6 b4b5 c8e6 e2e3 d8d7",
    "position fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "position fen 8/8/4k3/3p1p2/3P1P2/4K3/8/8 w - - 0 1",
    "position fen 2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1",
    "position fen 8/5P2/8/8/8/2k5/p7/4K3 w - - 0 1",
    "position startpos moves h2h4 g7g5 h4g5 h7h6 g5h6 g8f6 h6h7 h8g8 h7g8q",
]


def run(engine, depth, args=()):
    cmds = ["uci", "isready"]
    for p in POSITIONS:
        cmds += [p, "isready", f"go depth {depth}"]
    cmds.append("quit")
    out = []
    p = subprocess.Popen([engine, *args], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, text=True)
    p.stdin.write("uci\nisready\n")
    p.stdin.flush()
    results = []
    lines = []

    def until(prefix):
        while True:
            l = p.stdout.readline()
            if not l:
                raise SystemExit(f"{engine} stopped")
            l = l.strip()
            if l.startswith(prefix):
                return l
            lines.append(l)

    until("readyok")
    for pos in POSITIONS:
        p.stdin.write(pos + "\nisready\n")
        p.stdin.flush()
        until("readyok")
        lines.clear()
        p.stdin.write(f"go depth {depth}\n")
        p.stdin.flush()
        best = until("bestmove")
        info = []
        for l in lines:
            t = l.split()
            if t[:1] != ["info"] or "pv" not in t or "depth" not in t:
                continue
            d = int(t[t.index("depth") + 1])
            if d > depth:
                continue
            nodes = t[t.index("nodes") + 1] if "nodes" in t else "-"
            s = t.index("score")
            score = " ".join(t[s + 1:t.index("pv")])
            info.append((d, score, " ".join(t[t.index("pv") + 1:])))
        results.append((pos, info, best))
    p.stdin.write("quit\n")
    p.stdin.flush()
    p.wait()
    return results


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("reference")
    ap.add_argument("port")
    ap.add_argument("--depth", type=int, default=6)
    a = ap.parse_args()
    ref = run(a.reference, a.depth)
    port = run(a.port, a.depth, ("--strict",))  # the port as psion-uci
    bad = 0
    for (pos, ri, rb), (_, pi, pb) in zip(ref, port):
        same = ri == pi
        # The bestmove: Psion plays its best move when MOVE-NOW comes,
        # which may be in the next iteration.
        print(("same  " if same else "DIFFER") + "  " + pos)
        if not same:
            bad += 1
            for x, y in zip(ri + [None] * (len(pi) - len(ri)), pi + [None] * (len(ri) - len(pi))):
                print("   ref ", x, "\n   port", y)
    print(f"{len(ref) - bad} of {len(ref)} searches the same up to depth {a.depth}")
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
