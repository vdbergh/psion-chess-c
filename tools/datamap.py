#!/usr/bin/env python3
"""The map of the engine's data segment (docs/data.md).

    tools/datamap.py record PROG TRACE          a UCI session under the tracer
    tools/datamap.py report PROG TRACE          the summary, the map by page,
                                                the shared addresses
    tools/datamap.py detail PROG TRACE LO..HI   per address: writers, readers,
                                                the values written
    tools/datamap.py flows PROG TRACE LO..HI    the flows from writers to
                                                readers in the range

PROG is the program built by "make datamap" (with -DPSION_ACCESS_SITES and
adapter/tracer.c), TRACE the file the tracer writes ($PSION_DATAMAP). The
call sites are attributed to C functions with addr2line: the innermost
function that is not one of the accessors (machine.h, psion_vars.h), so a
static inline helper counts as its own function. Addresses and ranges in
hex.
"""
import collections
import os
import re
import subprocess
import sys
import time

# The session: the positions of the segment comparison (takebacks, new
# games, set-ups, promotions, game ends, an illegal position and move,
# book moves), then Psion's own time management, pondering, movetime
# and infinite.
POSITIONS = [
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
    "position startpos moves e2e5",
    "position startpos moves e2e4 e7e5 g1f3",
    "position fen rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1",
    "position fen rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1 moves d7d5 e4d5",
    "position startpos moves a2a4 h7h5 e2e4",
    "position startpos moves e2e4",
    "position startpos moves e2e4 c7c5 g1f3 d7d6",
]

ACCESSORS = {"psion_rb", "psion_rw", "psion_wb", "psion_ww",
             "get8", "get16", "set8", "set16"}


def record(prog, trace):
    env = dict(os.environ, PSION_DATAMAP=os.path.abspath(trace))
    p = subprocess.Popen([prog], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         text=True, env=env)

    def until(prefix):
        while True:
            line = p.stdout.readline()
            if not line:
                sys.exit(f"{prog} stopped")
            if line.startswith(prefix):
                return

    def send(s):
        p.stdin.write(s + "\n")
        p.stdin.flush()

    send("uci")
    send("isready")
    until("readyok")
    for pos in POSITIONS:
        send(pos)
        if pos.startswith("position"):
            send("go depth 6")
            until("bestmove")
    send("ucinewgame")
    send("position startpos moves d2d4 d7d5 c2c4")
    send("go wtime 20000 btime 20000 winc 100 binc 100")
    until("bestmove")
    send("position startpos moves d2d4 d7d5 c2c4 e7e6 b1c3")
    send("go ponder wtime 20000 btime 20000")
    time.sleep(0.5)
    send("ponderhit")
    until("bestmove")
    send("position fen 2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1")
    send("go movetime 1000")
    until("bestmove")
    send("position startpos moves e2e4 e7e5")
    send("go infinite")
    time.sleep(1)
    send("stop")
    until("bestmove")
    send("quit")
    p.wait()
    if not os.path.exists(trace):
        sys.exit(f"no trace in {trace}: is {prog} built with make datamap?")


class Trace:
    def __init__(self, prog, path):
        self.acc = []           # (site, address, write, size, count)
        self.flows = []         # (address, writer site, reader site, count)
        self.values = {}        # (size, address) -> (min, max)
        for line in open(path):
            t = line.split()
            if t[0] == "a":
                self.acc.append((int(t[1], 16), int(t[2], 16), int(t[3]),
                                 int(t[4]), int(t[5])))
            elif t[0] == "f":
                self.flows.append((int(t[1], 16), int(t[2], 16),
                                   int(t[3], 16), int(t[4])))
            elif t[0] == "v":
                self.values[(int(t[1]), int(t[2], 16))] = (int(t[3], 16),
                                                           int(t[4], 16))
        sites = sorted({a[0] for a in self.acc} | {f[2] for f in self.flows} |
                       {f[1] for f in self.flows if f[1]})
        self.site = {0: ("<initial>", "")}
        self.site.update(resolve(prog, sites))

    def name(self, s):
        return self.site[s][0]

    def file(self, s):
        return self.site[s][1]

    def by_address(self):
        r, w, size = (collections.defaultdict(set) for _ in range(3))
        for s, a, wr, n, _ in self.acc:
            (w if wr else r)[a].add(s)
            for b in range(n):
                size[(a + b) & 0xFFFF].add(n)
        return r, w, size


def resolve(prog, sites):
    """Site -> (function, source file without extension)."""
    out = {}
    chunk = 400
    for i in range(0, len(sites), chunk):
        part = sites[i:i + chunk]
        lines = subprocess.run(
            ["addr2line", "-a", "-f", "-i", "-e", prog] +
            ["%x" % (s - 1) for s in part],
            capture_output=True, text=True, check=True).stdout.split("\n")
        cur, frames = None, []

        def close():
            if cur is None:
                return
            pick = None
            for fn, loc in frames:
                f = os.path.basename(loc.split(":")[0])
                if f in ("machine.h", "psion_vars.h") or fn in ACCESSORS:
                    continue
                pick = (fn, re.sub(r"\.(c|cpp)$", "", f))
                break
            out[cur] = pick or (frames[-1][0] if frames else "?", "?")
        k = 0
        while k < len(lines):
            line = lines[k]
            if line.startswith("0x"):
                close()
                cur, frames = int(line, 16) + 1, []
                k += 1
            elif line and k + 1 < len(lines):
                frames.append((line, lines[k + 1]))
                k += 2
            else:
                k += 1
        close()
    return out


def ranges(addrs, gap):
    runs = []
    for a in sorted(addrs):
        if runs and a - runs[-1][1] <= gap:
            runs[-1][1] = a
        else:
            runs.append([a, a])
    return " ".join("%04X..%04X" % (lo, hi) for lo, hi in runs)


ADAPTER_READERS = {"psion_watch", "host_readw", "mem_word", "read_board"}


def report(tr):
    written, read = set(), set()
    for s, a, w, n, _ in tr.acc:
        for b in range(n):
            (written if w else read).add((a + b) & 0xFFFF)
    engine_read = {a for a, w, r, c in tr.flows
                   if tr.name(r) not in ADAPTER_READERS}
    print("Bytes touched: %d; only read (constants): %d; written: %d; "
          "written but never read by the engine: %d; call sites: %d" %
          (len(read | written), len(read - written), len(written),
           len(written - engine_read), len(tr.site) - 1))
    print("\nConstants:", ranges(read - written, 16))
    print("\nThe map by page (bytes touched; writers; readers, by file):")
    r, w, _ = tr.by_address()
    pages = collections.defaultdict(lambda: [0, collections.Counter(),
                                            collections.Counter()])
    for a in set(r) | set(w):
        p = pages[a & 0xFF00]
        p[0] += 1
        for s in w.get(a, ()):
            p[1][tr.file(s)] += 1
        for s in r.get(a, ()):
            p[2][tr.file(s)] += 1
    for k in sorted(pages):
        n, pw, pr = pages[k]
        print("  %04X %3d  W: %-40s R: %s" % (
            k, n, ",".join(m for m, _ in pw.most_common(6)) or "-",
            ",".join(m for m, _ in pr.most_common(8)) or "-"))
    print("\nShared addresses (writer-to-reader groups, by file, that do not "
          "meet):")
    edges = collections.defaultdict(set)
    for a, ws, rs, _ in tr.flows:
        if ws == 0 or tr.name(rs) in ADAPTER_READERS:
            continue
        edges[a].add(("w:" + tr.file(ws), "r:" + tr.file(rs)))
    runs = []
    for a in sorted(edges):
        parent = {}

        def find(x):
            parent.setdefault(x, x)
            while parent[x] != x:
                x = parent[x]
            return x
        for u, v in edges[a]:
            parent[find(u)] = find(v)
        groups = collections.defaultdict(set)
        for u, v in edges[a]:
            groups[find(u)] |= {u, v}
        if len(groups) < 2:
            continue
        g = tuple(sorted(" ".join(sorted(x)) for x in groups.values()))
        if runs and a - runs[-1][1] <= 2 and runs[-1][2] == g:
            runs[-1][1] = a
        else:
            runs.append([a, a, g])
    for lo, hi, g in runs:
        print("  %04X..%04X" % (lo, hi))
        for x in g:
            print("      " + x)


def parse_range(s):
    lo, hi = (int(x, 16) for x in s.split(".."))
    return lo, hi


def detail(tr, lo, hi):
    r, w, size = tr.by_address()
    names = lambda ss: ",".join(sorted({tr.name(s) for s in ss})) or "-"
    for a in range(lo, hi + 1):
        if a not in r and a not in w:
            continue
        v = tr.values.get((2, a)) or tr.values.get((1, a))
        print("%04X %s %-13s W: %s\n     R: %s" % (
            a, "w" if 2 in size[a] else "b",
            "[%04X..%04X]" % v if v else "", names(w.get(a, ())),
            names(r.get(a, ()))))


def flows(tr, lo, hi):
    pairs = collections.Counter()
    for a, ws, rs, c in tr.flows:
        if lo <= a <= hi:
            pairs[(tr.name(ws), tr.name(rs))] += c
    for (ws, rs), c in sorted(pairs.items(), key=lambda x: -x[1]):
        print("%10d  %-30s -> %s" % (c, ws, rs))


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    cmd, prog, trace = sys.argv[1:4]
    if cmd == "record":
        record(prog, trace)
        return
    tr = Trace(prog, trace)
    if cmd == "report":
        report(tr)
    elif cmd == "detail" and len(sys.argv) == 5:
        detail(tr, *parse_range(sys.argv[4]))
    elif cmd == "flows" and len(sys.argv) == 5:
        flows(tr, *parse_range(sys.argv[4]))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
