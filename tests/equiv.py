#!/usr/bin/env python3
"""The equivalence check: one UCI session, searched without timing
($PSION_DETERMINISTIC), and every make of every search ($PSION_MAKES)
and every info line compared, with the expected file or with another
build. With --strict (tests/equiv.expected) or in the default mode
(--stateless, tests/equiv-default.expected). It checks the program as a whole, through what it does, so it
holds whatever the engine's data look like inside.

    tests/equiv.py ENGINE...               compare with the expected file
    tests/equiv.py --write ENGINE...       write the expected file
    tests/equiv.py --base BASE ENGINE...   compare with the build BASE (a
                                           path), make by make
    tests/equiv.py --stateless ...         without --strict (the default
                                           mode), against
                                           tests/equiv-default.expected

ENGINE... is the command, e.g. wine psion.exe. The session: positions
from the start and from FENs, book moves, castling, en passant,
promotions and underpromotions, mates and stalemate, repetitions, and
takebacks and new games between the searches (the adapter syncs the
GUI's position by moves where it can).
"""
import hashlib
import os
import re
import subprocess
import sys
import tempfile

DEPTH = 5
SESSION = [
    "position startpos moves a2a4 h7h5",
    "position startpos moves a2a4 h7h5 e2e4 e7e5",
    "position startpos moves a2a4 h7h5 e2e4 e7e5 g1f3 b8c6",
    "position startpos moves b2b4 e7e5 c1b2 d7d6 b4b5 c8e6 e2e3 d8d7",
    "position fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "position fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R b Kq - 0 1",
    "ucinewgame",
    "position fen 8/8/4k3/3p1p2/3P1P2/4K3/8/8 w - - 0 1",
    "position fen 2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1",
    "position fen 8/5P2/8/8/8/2k5/p7/4K3 w - - 0 1",
    "position fen 8/5P2/8/8/8/2k5/p7/4K3 w - - 0 1 moves f7f8n a2a1q",
    "position fen 8/5P2/8/8/8/2k5/p7/4K3 w - - 0 1 moves f7f8r a2a1b",
    "position startpos moves h2h4 g7g5 h4g5 h7h6 g5h6 g8f6 h6h7 h8g8 h7g8q",
    "position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1",
    "position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1 moves a1a8",
    "position startpos moves f2f3 e7e5 g2g4 d8h4",
    "position startpos moves g2g4 e7e5 f2f3",
    "position fen 7k/5Q2/6K1/8/8/8/8/8 b - - 0 1",
    "position fen 4k3/8/8/8/8/8/8/4K2R w K - 0 1",
    "position fen 8/8/8/8/8/8/8/K6k w - - 0 1",
    "position startpos moves g1f3 g8f6 f3g1 f6g8 g1f3 g8f6 f3g1 f6g8",
    "position fen 4k3/4R3/8/8/8/8/8/4K3 w - - 0 1",
    "position startpos moves e2e4 e7e5",
    "position startpos moves e2e4 e7e5 g1f3",
    "position fen rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1",
    "position fen rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1 moves d7d5 e4d5",
    "position startpos moves a2a4 h7h5 e2e4",
    "position startpos moves e2e4",
    "position startpos moves e2e4 c7c5 g1f3 d7d6",
    "position fen r3k2r/pp3ppp/1np1pn2/q2pP3/3P4/2NB1N2/PPP2PPP/R2QK2R w KQkq d6 0 10",
    "position fen r1b1k2r/ppppnppp/2n2q2/2b5/3NP3/2P1B3/PP3PPP/RN1QKB1R w KQkq - 0 7",
    "position fen 8/5pk1/6p1/3P4/1p3P2/1P4P1/5K2/8 b - - 0 40",
    # the late middle game without queens (the pawns' files), castled on
    # the queen's side, pawns on the seventh rank with either to move
    "position fen r3k2r/ppp2ppp/2b5/8/8/2B5/PPP2PPP/R3K2R w KQkq - 0 1",
    "position fen 2kr1bnr/pppqpppp/2n5/3p1b2/3P1B2/2N5/PPPQPPPP/2KR1BNR w - - 0 1",
    "position fen 8/1P6/8/8/8/8/6p1/K6k w - - 0 1",
    "position fen 8/1P6/8/8/8/8/6p1/K6k b - - 0 1",
]

HERE = os.path.dirname(os.path.abspath(__file__))
EXPECTED = os.path.join(HERE, "equiv.expected")
EXPECTED_DEFAULT = os.path.join(HERE, "equiv-default.expected")


STATELESS = False


def strict_by_flag(engine):
    """Whether the engine takes --strict (since 2026-12-22); before, it
    had the UCI option Keep State instead (for --base)."""
    h = subprocess.run(engine + ["--help"], stdout=subprocess.PIPE,
                       stderr=subprocess.DEVNULL, text=True)
    return "--strict" in h.stdout


def run(engine):
    """The session's output and each search's makes."""
    option = ""
    if not STATELESS:
        if strict_by_flag(engine):
            engine = engine + ["--strict"]
        else:
            option = "setoption name Keep State value true\n"
    d = tempfile.mkdtemp(prefix="psion-equiv.")
    makes_path = os.path.join(d, "makes.txt")
    env = dict(os.environ, PSION_DETERMINISTIC="1", PSION_MAKES=makes_path)
    p = subprocess.Popen(engine, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, text=True, env=env)
    assert p.stdin and p.stdout
    stdout = p.stdout
    out = []

    def until(prefix):
        while True:
            line = stdout.readline()
            if not line:
                sys.exit("equiv: the engine stopped")
            # Not currmove: it depends on the wall clock (after a second;
            # a slow machine, qemu, gets there at these depths).
            if (line.startswith(("info", "bestmove"))
                    and " currmove " not in line):
                out.append(re.sub(r" (time|nps|hashfull) \d+", "",
                                  line.rstrip("\n")))
            if line.startswith(prefix):
                return

    p.stdin.write("uci\n" + option + "isready\n")
    p.stdin.flush()
    until("readyok")
    for cmd in SESSION:
        out.append(cmd)
        p.stdin.write(cmd + "\nisready\n")
        p.stdin.flush()
        until("readyok")
        if cmd.startswith("position"):
            p.stdin.write("go depth %d\n" % DEPTH)
            p.stdin.flush()
            until("bestmove")
    p.stdin.write("quit\n")
    p.stdin.close()
    p.wait()
    searches = []
    with open(makes_path) as f:
        for line in f:
            if line.startswith("s "):
                searches.append([])
            elif line.startswith(("m ", "k")):
                searches[-1].append(line.strip())
    os.unlink(makes_path)
    os.rmdir(d)
    return out, searches


def summary(out, searches):
    """The output, each search's makes as a count and a hash."""
    lines = list(out)
    for i, s in enumerate(searches):
        h = hashlib.sha256("\n".join(s).encode()).hexdigest()[:16]
        lines.append("search %d: %d makes %s" % (i + 1, len(s), h))
    return lines


class Rules:
    """Whether moves are legal, asked of the program (it reports an illegal
    move of a "position" command)."""

    def __init__(self, engine):
        self.proc = subprocess.Popen(engine, stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, text=True)
        self.send("uci")
        self.until("uciok")

    def send(self, line):
        self.proc.stdin.write(line + "\n")
        self.proc.stdin.flush()

    def until(self, prefix):
        lines = []
        for line in self.proc.stdout:
            if line.startswith(prefix):
                return lines
            lines.append(line)
        raise RuntimeError("the program ended")

    def legal(self, position, moves):
        if " moves " not in position:
            position += " moves"
        self.send(position + " " + " ".join(moves))
        self.send("isready")
        return not any(l.startswith("info string Illegal")
                       for l in self.until("readyok"))

    def close(self):
        self.send("quit")
        self.proc.wait()


def line_of(text):
    """The moves of an info line's pv, or of a bestmove and its ponder."""
    words = text.split()
    if words[:1] == ["info"] and "pv" in words:
        return words[:words.index("pv") + 1], words[words.index("pv") + 1:]
    if words[:1] == ["bestmove"]:
        return words[:1], [w for w in words[1:] if w != "ponder"]
    return None, None


def same_but_guess(x, y, position, rules):
    """Whether y is x but for promotions' pieces that x (psion-uci's, which
    could not see them) guessed: the first of q, n, r, b with which the
    rest of the line works. A piece may differ only where the guess was
    not the only piece that works (y's line, from that promotion on)."""
    hx, mx = line_of(x)
    hy, my = line_of(y)
    if hx is None or hx != hy or len(mx) != len(my) or not rules:
        return False
    if x.split()[0] == "bestmove" and (x.count("ponder") != y.count("ponder")):
        return False
    for i, (a, b) in enumerate(zip(mx, my)):
        if a == b:
            continue
        if len(a) != 5 or len(b) != 5 or a[:4] != b[:4]:
            return False
        works = [p for p in "qnrb"
                 if rules.legal(position, my[:i] + [a[:4] + p] + my[i + 1:])]
        if len(works) < 2:
            return False
    return True


def compare(a, b, name_a, name_b, rules=None):
    """The first differences of two lists of lines; True if equal (or, with
    rules, but for promotions' pieces psion-uci guessed, same_but_guess())."""
    if a == b:
        return True
    shown = 0
    ok = True
    position = "position startpos"
    for i in range(max(len(a), len(b))):
        x = a[i] if i < len(a) else "(none)"
        y = b[i] if i < len(b) else "(none)"
        if x.startswith("position "):
            position = x
        if x != y and same_but_guess(x, y, position, rules):
            print("  guessed by psion-uci: %s\n  the engine's piece:   %s"
                  % (x, y))
            continue
        if x != y:
            ok = False
            print("  %s: %s\n  %s: %s" % (name_a, x, name_b, y))
            shown += 1
            if shown == 10:
                break
    return ok


def main():
    global STATELESS
    args = sys.argv[1:]
    write = base = None
    if args and args[0] == "--stateless":
        STATELESS, args = True, args[1:]
    if args and args[0] == "--write":
        write, args = True, args[1:]
    elif len(args) > 1 and args[0] == "--base":
        base, args = [args[1]], args[2:]
    if not args:
        sys.exit(__doc__)
    expected_file = EXPECTED_DEFAULT if STATELESS else EXPECTED
    out, searches = run(args)
    n = sum(len(s) for s in searches)
    lines = summary(out, searches)
    if write:
        with open(expected_file, "w") as f:
            f.write("\n".join(lines) + "\n")
        print("equiv: wrote %s (%d searches, %d makes)"
              % (expected_file, len(searches), n))
        return
    if base:
        out_b, searches_b = run(base)
        ok = compare(out_b, out, "base", "this")
        for i in range(max(len(searches), len(searches_b))):
            a = searches_b[i] if i < len(searches_b) else []
            b = searches[i] if i < len(searches) else []
            if a != b:
                ok = False
                k = next((j for j in range(min(len(a), len(b)))
                          if a[j] != b[j]), min(len(a), len(b)))
                print("  search %d (%s): the makes differ from make %d "
                      "(%d and %d makes)" % (i + 1, SESSION_POS[i], k + 1,
                                             len(a), len(b)))
                break
    else:
        with open(expected_file) as f:
            expected = f.read().splitlines()
        # The expected file is psion-uci's output; the program now shows
        # the promotions' pieces Psion chose.
        rules = Rules(args)
        ok = compare(expected, lines, "expected", "this", rules)
        rules.close()
    print("equiv%s: %d searches, %d makes: %s"
          % (" (default mode)" if STATELESS else "", len(searches), n,
             "the same" if ok else "DIFFERENT"))
    sys.exit(0 if ok else 1)


SESSION_POS = [c for c in SESSION if c.startswith("position")]

if __name__ == "__main__":
    main()
