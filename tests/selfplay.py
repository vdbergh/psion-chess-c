#!/usr/bin/env python3
"""Record a self-play game with the reference, for psion-harness game.

    tests/selfplay.py DIR [--plies N] [--movetime MS] [--moves M1 M2 ...]

Runs the reference (ref/psion-uci/psion, built with
validation/reference.patch) on DOSBox's normal core with PSION_SNAP=DIR,
in one session: from the start position (after the given opening moves)
Psion plays both sides, one "position startpos moves ..." and "go
movetime MS" per ply. The commands sent are written to DIR/script.uci,
so that

    build/psion-harness game DIR/script.uci DIR

plays the same game with the port and checks every search.
"""
import argparse
import os
import subprocess
import sys
import time

here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--plies", type=int, default=20)
    ap.add_argument("--movetime", type=int, default=500)
    ap.add_argument("--moves", nargs="*", default=[])
    args = ap.parse_args()
    os.makedirs(args.dir, exist_ok=True)
    env = dict(os.environ, PSION_CORE="normal", PSION_SNAP=args.dir)
    env.setdefault("PSION_DIR", os.path.join(here, "..", "PSION", "psion-uci", "data"))
    p = subprocess.Popen([os.path.join(here, "ref", "psion-uci", "psion")],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, text=True, env=env)
    script = []

    def send(cmd):
        p.stdin.write(cmd + "\n")
        p.stdin.flush()
        script.append(cmd)

    def wait_for(prefix):
        while True:
            line = p.stdout.readline()
            if not line:
                sys.exit("the reference stopped")
            if line.startswith(prefix):
                return line.split()

    send("uci")
    wait_for("uciok")
    send("isready")
    wait_for("readyok")
    moves = list(args.moves)
    for ply in range(args.plies):
        send("position startpos" + (" moves " + " ".join(moves) if moves else ""))
        send(f"go movetime {args.movetime}")
        best = wait_for("bestmove")
        if len(best) < 2 or best[1] in ("0000", "(none)"):
            break
        moves.append(best[1])
        print(ply + 1, best[1], flush=True)
    send("quit")
    p.wait()
    with open(os.path.join(args.dir, "script.uci"), "w") as f:
        f.write("\n".join(script) + "\n")
    with open(os.path.join(args.dir, "moves.txt"), "w") as f:
        f.write(" ".join(moves) + "\n")


if __name__ == "__main__":
    main()
