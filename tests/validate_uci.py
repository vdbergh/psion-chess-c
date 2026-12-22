#!/usr/bin/env python3
"""Validate the port against psion-uci, make by make, through UCI.

    tests/validate_uci.py [--reference REF] [--port PORT] [--depth N] [--keep DIR]

Sends the same UCI session (positions from the start and from FENs, a
search for each, one after the other in one session, so that Psion takes
moves back and starts new games between them) to

- the reference: psion-uci with validation/reference.patch (built in
  ref/psion-uci), on DOSBox's normal core, which records the moves of
  every make of each search (PSION_SNAP);
- the port (./psion), which records the same with PSION_MAKES.

Both search with "go infinite" and PSION_VALIDATE_DEPTH=N: MOVE-NOW comes
at the first keyboard poll of the search at which the iteration counter
has changed and the iteration before reaches depth N, in both the same
(the patch gives psion-uci the key itself). So the searches end at the
same make, and Psion's state after them (killers, move lists) is the
same: the next search starts from the same state too. Once the search
has ended (the reference's dump after it, or "e" in the port's trace),
"stop" brings the bestmove.

Every search must have the same makes, in the same order, and MOVE-NOW
at the same make.
"""
import argparse
import glob
import os
import subprocess
import sys
import tempfile
import time

here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Positions in session order. Consecutive positions that extend each
# other, or not, make Psion take back, enter moves, or start a new game.
POSITIONS = [
    "position startpos moves a2a4 h7h5",
    "position startpos moves a2a4 h7h5 e2e4 e7e5",
    "position startpos moves a2a4 h7h5 e2e4 e7e5 g1f3 b8c6",
    "position startpos moves b2b4 e7e5 c1b2 d7d6 b4b5 c8e6 e2e3 d8d7",
    "position fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "position fen 8/8/4k3/3p1p2/3P1P2/4K3/8/8 w - - 0 1",
    "position fen 2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1",
    "position fen 8/5P2/8/8/8/2k5/p7/4K3 w - - 0 1",
    "position fen 8/5P2/8/8/8/2k5/p7/4K3 w - - 0 1 moves f7f8n a2a1q",
    "position startpos moves h2h4 g7g5 h4g5 h7h6 g5h6 g8f6 h6h7 h8g8 h7g8q",
    "position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1",
    "position startpos moves g2g4 e7e5 f2f3",
    # Book moves last: Psion chooses among them at random (see
    # docs/porting/harness.md), so after one the two sessions may differ.
    "position startpos moves e2e4",
    "position startpos moves e2e4 c7c5 g1f3 d7d6",
]


def session(cmd, env, done):
    """done(k): whether the k-th search (from 1) has ended."""
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, text=True, env=env)

    def until(prefix):
        while True:
            line = p.stdout.readline()
            if not line:
                sys.exit(f"{cmd[0]} stopped")
            if line.startswith(prefix):
                return line.split()

    p.stdin.write("uci\nisready\n")
    p.stdin.flush()
    until("readyok")
    best = []
    for k, pos in enumerate(POSITIONS, 1):
        p.stdin.write(f"{pos}\nisready\ngo infinite\n")
        p.stdin.flush()
        until("readyok")
        end = time.time() + 600
        while not done(k):
            if time.time() > end:
                sys.exit(f"{cmd[0]}: search {k} does not end")
            time.sleep(0.05)
        p.stdin.write("stop\n")
        p.stdin.flush()
        best.append(until("bestmove")[1])
    p.stdin.write("quit\n")
    p.stdin.flush()
    p.wait()
    return best


def reference_searches(d):
    """[(makes, index of MOVE-NOW in makes or None)] from PSION_SNAP."""
    out = []
    for t in sorted(glob.glob(os.path.join(d, "*-trace.txt"))):
        makes, k = [], None
        for line in open(t):
            if line.startswith("m "):
                makes.append(line.split()[1])
            elif line.startswith("k ") and k is None:
                k = len(makes)
        out.append((makes, k))
    return out


def port_searches(path):
    out = []
    for line in open(path):
        if line.startswith("s "):
            out.append(([], None))
        elif line.startswith("m "):
            out[-1][0].append(line.split()[1])
        elif line.startswith("k") and out and out[-1][1] is None:
            out[-1] = (out[-1][0], len(out[-1][0]))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--reference", default=os.path.join(here, "ref", "psion-uci", "psion"))
    ap.add_argument("--port", default=os.path.join(here, "psion"))
    ap.add_argument("--depth", type=int, default=5)
    ap.add_argument("--keep", help="directory for the recordings")
    a = ap.parse_args()
    d = a.keep or tempfile.mkdtemp(prefix="psion-validate-")
    os.makedirs(d, exist_ok=True)
    env = dict(os.environ)
    env.setdefault("PSION_DIR", os.path.join(here, "..", "PSION", "psion-uci", "data"))
    ref_dir = os.path.join(d, "reference")
    os.makedirs(ref_dir, exist_ok=True)
    depth = str(a.depth)
    ref_best = session([a.reference],
                       dict(env, PSION_CORE="normal", PSION_SNAP=ref_dir,
                            PSION_VALIDATE_DEPTH=depth),
                       lambda k: os.path.exists(os.path.join(ref_dir, f"{k:03d}-after.bin")))
    port_file = os.path.join(d, "port-makes.txt")

    def port_done(k):
        try:
            return sum(1 for l in open(port_file) if l.startswith("e")) >= k
        except OSError:
            return False
    # The port as psion-uci: --strict.
    port_best = session([a.port, "--strict"], dict(env, PSION_MAKES=port_file,
                                       PSION_VALIDATE_DEPTH=depth), port_done)
    ref = reference_searches(ref_dir)
    port = port_searches(port_file)
    fail = 0
    if len(ref) != len(port):
        print(f"FAIL: {len(ref)} searches in the reference, {len(port)} in the port")
        fail = 1
    for i, ((rm, rk), (pm, pk), pos, rb, pb) in enumerate(zip(ref, port, POSITIONS, ref_best, port_best)):
        common = 0
        for x, y in zip(rm, pm):
            if x != y:
                break
            common += 1
        ok = rm == pm and rk == pk
        fail |= not ok
        print(f"{'ok  ' if ok else 'FAIL'} search {i + 1}: {common} makes the same"
              f" (reference {len(rm)}, port {len(pm)}, MOVE-NOW at"
              f" {rk}/{pk}), bestmove {rb}/{pb}: {pos}")
    print(f"recordings in {d}")
    return fail


if __name__ == "__main__":
    sys.exit(main())
