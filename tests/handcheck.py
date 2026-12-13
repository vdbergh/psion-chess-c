#!/usr/bin/env python3
"""Searches through the UCI program built with -DPSION_CHECK_HANDWRITTEN
(make handcheck), which runs each routine rewritten by hand and its lifted
version from the same state at every call, and stops at the first
difference. The positions are chosen to reach every part of the rewritten
code: both sides to move, castling both ways, en passant, promotions
(with and without captures, and blocked), double steps, pins, pawns
on the seventh rank in pawn endings, and double check. Measured with gcov (2026-12-13),
they reach every line of the hand-written files but the checks for
faults and:
- in engine/attacked.c, the store of the double-check flag (1B41: 1B1D
  is used only in some iterations and by the game loop);
- in engine/escape.c (90%), taking a checking pawn en passant (2205,
  2211) and the order "take the checker first" of 206B (2087): the
  search asks for a reply only at some plies.

Usage: tests/handcheck.py PROGRAM [DEPTH]
"""
import subprocess
import sys

POSITIONS = [
    "startpos",
    "startpos moves e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 a7a6",
    # Castling both ways, for both sides (kiwipete).
    "fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R b KQkq - 0 1",
    # En passant, white and black.
    "startpos moves e2e4 a7a6 e4e5 d7d5",
    "startpos moves a2a3 e7e5 a3a4 e5e4 d2d4",
    # Promotions: quiet, capturing, blocked; both sides.
    "fen 1r2k3/2P5/8/8/8/8/5p2/3K2R1 w - - 0 1",
    "fen 1r2k3/2P5/8/8/8/8/5p2/3K2R1 b - - 0 1",
    "fen 2n1k3/2P5/8/8/8/8/8/3K4 w - - 0 1",
    # Pawn endings and checks.
    "fen 8/8/4k3/3p1p2/3P1P2/4K3/8/8 w - - 0 1",
    "fen 8/5P2/8/8/8/2k5/p7/4K3 w - - 0 1",
    "fen 2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1",
    "fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1",
    # Pawns on the seventh rank in pawn endings, the promotion square
    # attacked by one or both kings; each side to move.
    "fen k7/1P6/2K5/8/8/8/8/8 w - - 0 1",
    "fen k7/1P6/2K5/8/8/8/8/8 b - - 0 1",
    "fen 8/1P6/k7/8/8/8/8/7K w - - 0 1",
    "fen 8/1P6/k7/8/8/8/8/7K b - - 0 1",
    "fen 8/8/8/8/8/2k5/1p6/K7 w - - 0 1",
    "fen 8/8/8/8/8/2k5/1p6/K7 b - - 0 1",
    "fen 7k/8/8/8/8/K7/1p6/8 w - - 0 1",
    "fen 7k/8/8/8/8/K7/1p6/8 b - - 0 1",
    "fen k7/1PK5/8/8/8/8/8/8 b - - 0 1",
    "fen 8/8/8/8/8/8/1pk5/K7 w - - 0 1",
    # Double check (a knight discovering a rook's check), both sides.
    "fen 4k3/8/8/8/4N3/8/8/4R2K w - - 0 1",
    "fen 4r2k/8/8/4n3/8/8/8/4K3 b - - 0 1",
    "fen 4k3/8/8/8/4N3/8/8/4R2K w - - 0 1 moves e4d6",
    "fen 4r2k/8/8/4n3/8/8/8/4K3 b - - 0 1 moves e5d3",
    # Check by a pawn's double step, answered by taking it en passant.
    "fen 8/3p4/8/4P3/4K3/8/8/7k b - - 0 1 moves d7d5",
    "fen 7K/8/8/4k3/4p3/8/3P4/8 w - - 0 1 moves d2d4",
    "fen 8/3p4/8/4P3/4K3/8/8/7k b - - 0 1",
    "fen 7K/8/8/4k3/4p3/8/3P4/8 w - - 0 1",
    # Checks by captures, and mates.
    "fen r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5Q2/PPPP1PPP/RNB1K1NR w KQkq - 0 1",
    "fen rnb1kbnr/pppp1ppp/8/4p3/5PPq/8/PPPPP2P/RNBQKBNR w KQkq - 0 1",
    "fen 6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1",
]


def main():
    prog = sys.argv[1].split()
    depth = sys.argv[2] if len(sys.argv) > 2 else "6"
    p = subprocess.Popen(prog, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, text=True, bufsize=1)

    def send(s):
        try:
            p.stdin.write(s + "\n")
            p.stdin.flush()
        except BrokenPipeError:
            pass                # it stopped: wait() reads what it said

    def wait(prefix):
        for line in p.stdout:
            if line.startswith(prefix):
                return line.strip()
        return None

    send("uci")
    wait("uciok")
    for pos in POSITIONS:
        send("ucinewgame")
        send("position " + pos)
        send("isready")
        if wait("readyok") is None:
            break
        send("go depth " + depth)
        best = wait("bestmove")
        if best is None:
            break
        print(f"{best:20} {pos}")
    else:
        send("quit")
        p.wait()
        print("handcheck: OK")
        return 0
    p.kill()
    print(p.stderr.read(), end="")
    print("handcheck: FAILED")
    return 1


if __name__ == "__main__":
    sys.exit(main())
