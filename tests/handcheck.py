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
  search asks for a reply only at some plies;
- what is used only in the iterations whose counter 5A67 has its low
  two bits clear, which the UCI program's levels never have (their
  steps are odd): the rotation of the root list (11F8, engine/
  rootlist.c), 163A (engine/lines.c), the open window (0FD8,
  engine/schedule.c) and their schedule (195B, engine/ply.c);
- in engine/repeat.c, the fifty-move limit of 41A1 (100 plies without
  an irreversible move within the search) and a piece moved twice in
  a transposition into the book (4373);
- in engine/schedule.c (90%), the levels the UCI program does not use
  (725A negative, or without a time in the table at 0417), the time
  per move when the schedule is behind (0EAD) or the time left is
  short (0EEE), and some steps (after step 9, the most 1Bh, and on
  past half the time, FC9).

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
    # The set-up (3679): the kings castled on opposite wings (the pawn
    # storms); endings without pawns, about even (3C59) and not.
    "startpos moves e2e4 d7d5 g1f3 c8g4 f1e2 b8c6 e1g1 d8d7 d2d3 e8c8",
    "fen 8/8/3k4/8/8/2KR4/8/3r4 w - - 0 1",
    "fen 8/8/3k4/8/8/2KR4/8/3b4 b - - 0 1",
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
    # Less material, for the set-up of the evaluation's tables by the
    # game's phase (3679: 386E, 38BF): queens and bishops off, queens
    # off, then more.
    "fen r3k2r/pppp1ppp/2n2n2/4p3/4P3/2N2N2/PPPP1PPP/R3K2R w KQkq - 0 1",
    "fen r1b1kb1r/pppp1ppp/2n2n2/4p3/4P3/2N2N2/PPPP1PPP/R1B1KB1R w KQkq - 0 1",
    "fen 2b1kb1r/pppp1ppp/5n2/4p3/4P3/5N2/PPPP1PPP/2B1KB1R w Kk - 0 1",
    "fen 4k3/pppr1ppp/2n5/8/8/2N5/PPPR1PPP/4K3 w - - 0 1",
    # Black castled on the queen's side, and on the king's side with
    # the g-pawn moved (the king tables, engine/kings.c).
    "startpos moves e2e4 d7d5 e4d5 d8d5 b1c3 d5a5 d2d4 c8f5 g1f3 b8c6 f1e2 e8c8",
    "startpos moves e2e4 e7e5 g1f3 b8c6 f1c4 g7g6 d2d3 f8g7 e1g1 g8f6 b1c3 e8g8",
    # King, bishop and knight against king, both colours, the bare king
    # in a corner (3D55, 3D74).
    "fen k7/8/8/8/8/8/8/1BN1K3 w - - 0 1",
    "fen 1bn1k3/8/8/8/8/8/8/K7 b - - 0 1",
    # The queens off, with a pawn and a piece in front of the kings
    # (3F9D).
    "fen 2b1kb1r/pppppppp/5n2/8/8/5N2/PPPPPPPP/2B1KB1R w Kk - 0 1",
    "fen 2b1k2r/ppppbppp/5n2/4p3/4P3/5N2/PPPPBPPP/2B1K2R w Kk - 0 1",
    # Transpositions into the book (4373), and a repeated position
    # (41A1).
    "startpos moves g1f3 d7d5 d2d4",
    "startpos moves g1f3 g8f6 c2c4 e7e6 d2d4",
    "startpos moves g1f3 g8f6 f3g1 f6g8 g1f3 g8f6 f3g1 f6g8",
    # Checks by captures, and mates.
    "fen r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5Q2/PPPP1PPP/RNB1K1NR w KQkq - 0 1",
    "fen rnb1kbnr/pppp1ppp/8/4p3/5PPq/8/PPPPP2P/RNBQKBNR w KQkq - 0 1",
    "fen 6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1",
]

# Searches by Psion's own time management (level 11, as with wtime and
# btime), for the time per move and the steps of the iterations
# (engine/schedule.c): at the start, later in a game, for a recapture,
# and for the last move before the time control.
OPERA = ("startpos moves e2e4 e7e5 g1f3 d7d6 d2d4 c8g4 d4e5 g4f3 d1f3 d6e5"
         " f1c4 g8f6 f3b3 d8e7 b1c3 c7c6 c1g5 b7b5 c3b5 c6b5 c4b5 b8d7"
         " e1c1 a8d8 d1d7 d8d7 h1d1 e7e6 b5d7")
# 38 plies: the last move before the time control at move 20.
QUIET = ("startpos moves a2a3 a7a5 a1a2 a5a4 a2a1 a8a5 a1a2 a5a6 a2a1 a6a7"
         " a1a2 a7a5 a2a1 a5a6 a1a2 a6a7 a2a1 a7a8 a1a2 b7b5 a2a1 a8a5 a1a2"
         " a5a6 a2a1 a6a7 a1a2 a7a5 a2a1 a5a6 a1a2 a6a7 a2a1 a7a8 a1a2 b5b4"
         " a2a1 a8a5")
TIMED = [
    ("startpos", "wtime 1000 btime 1000"),
    ("startpos moves e2e4 d7d5 e4d5", "wtime 1000 btime 1000"),
    (OPERA, "wtime 1000 btime 1000"),
    (OPERA, "wtime 10000 btime 10000"),
    (QUIET, "wtime 1000 btime 1000"),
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
    for pos, go in [(pos, "depth " + depth) for pos in POSITIONS] + TIMED:
        send("ucinewgame")
        send("position " + pos)
        send("isready")
        if wait("readyok") is None:
            break
        send("go " + go)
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
