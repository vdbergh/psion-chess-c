#!/usr/bin/env python3
"""Search a few positions to a fixed depth and compare the node counts
with tests/nodes.expected: a quick check that a change to the engine
code keeps the search the same (the same nodes is the same search, as
far as a count can tell). Part of make quick.

    tests/nodes.py [--write] ENGINE...   compare (or write
                                         tests/nodes.expected); ENGINE...
                                         the command, e.g. wine psion.exe
"""
import os
import subprocess
import sys

DEPTH = 7
POSITIONS = [
    # a book move
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
    # castling both ways, en passant
    "r3k2r/pp3ppp/1np1pn2/q2pP3/3P4/2NB1N2/PPP2PPP/R2QK2R w KQkq d6 0 10",
    # promotions
    "8/1P4k1/8/8/8/8/5Kp1/8 w - - 0 1",
    # tactics, checks
    "r1b1k2r/ppppnppp/2n2q2/2b5/3NP3/2P1B3/PP3PPP/RN1QKB1R w KQkq - 0 7",
    # an ending
    "8/5pk1/6p1/3P4/1p3P2/1P4P1/5K2/8 b - - 0 40",
]

HERE = os.path.dirname(os.path.abspath(__file__))
EXPECTED = os.path.join(HERE, "nodes.expected")


def nodes(engine, fen):
    cmds = "uci\nisready\nposition fen %s\ngo depth %d\n" % (fen, DEPTH)
    p = subprocess.Popen(engine, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, text=True)
    assert p.stdin and p.stdout
    p.stdin.write(cmds)
    p.stdin.flush()
    count = None
    for line in p.stdout:
        words = line.split()
        if "nodes" in words:
            count = int(words[words.index("nodes") + 1])
        if line.startswith("bestmove"):
            break
    p.stdin.write("quit\n")
    p.stdin.close()
    p.wait()
    return count


def main():
    engine = [a for a in sys.argv[1:] if a != "--write"]
    counts = [nodes(engine, fen) for fen in POSITIONS]
    if "--write" in sys.argv:
        with open(EXPECTED, "w") as f:
            for fen, n in zip(POSITIONS, counts):
                f.write("%d %s\n" % (n, fen))
        print("nodes: written")
        return 0
    with open(EXPECTED) as f:
        expected = [int(line.split()[0]) for line in f]
    if None in counts:
        print("nodes: no count for %s" % POSITIONS[counts.index(None)])
        return 1
    bad = [(fen, n, e) for fen, n, e in zip(POSITIONS, counts, expected) if n != e]
    for fen, n, e in bad:
        print("nodes: %s: %s, expected %d" % (fen, n, e))
    print("nodes: FAILED" if bad else "nodes: OK")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
