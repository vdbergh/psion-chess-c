"""UCI integration tests: drive the real program through the protocol.

From psion-uci's tests/uci_test.py (the same author), less the tests
of its options for the emulated PC (Cycles, Speed, UCI_Elo, --cycles,
--speed, --elo-options), which the port does not have.

usage: python3 -I uci_test.py ENGINE_COMMAND

ENGINE_COMMAND is the program, optionally with a wrapper, e.g.
"wine ../psion.exe". Set PSION_DIR if Psion's files are not in "data"
next to the program.

The engine runs with --verbose; its diagnostics (stderr) are written to
uci_test.log.
"""
import os
import queue
import re
import shlex
import subprocess
import sys
import tempfile
import threading
import time
import unittest

PSION = None
LOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'uci_test.log')


class Engine:
    def __init__(self, args=('--verbose',), stderr=None):
        self.log = open(LOG, 'a')
        # Binary, so that "\r\n" line ends stay visible (see _read).
        self.proc = subprocess.Popen(shlex.split(PSION) + list(args),
                                     stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE,
                                     stderr=stderr or self.log, bufsize=0)
        self.lines = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for raw in self.proc.stdout:
            line = raw.decode('utf-8', 'replace')
            # Lines must end in "\n" only: "\r\n" breaks GUIs that run
            # the Windows engine under Wine.
            if line.endswith('\r\n'):
                line = 'LINE ENDS IN CR: ' + line
            self.lines.put(line.strip())

    def send(self, line):
        self.proc.stdin.write((line + '\n').encode())
        self.proc.stdin.flush()

    def expect(self, prefix, timeout):
        """Return the first line starting with prefix; the lines before
        it are returned too."""
        seen = []
        end = time.time() + timeout
        while True:
            try:
                line = self.lines.get(timeout=max(end - time.time(), 0.01))
            except queue.Empty:
                raise AssertionError('no %r within %ss, got %r'
                                     % (prefix, timeout, seen))
            if line.startswith(prefix):
                return line, seen
            seen.append(line)

    def silent(self, duration):
        """Return the lines output during duration seconds."""
        seen = []
        end = time.time() + duration
        while time.time() < end:
            try:
                seen.append(self.lines.get(timeout=end - time.time()))
            except queue.Empty:
                pass
        return seen

    def ready(self, timeout=60):
        self.send('isready')
        self.expect('readyok', timeout)

    def close(self):
        if self.proc.poll() is None:
            self.send('quit')
            try:
                self.proc.wait(10)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        self.proc.stdin.close()
        self.proc.stdout.close()
        self.log.close()


class Board:
    """Just enough chess to replay a UCI move list (no legality checks)."""

    def __init__(self, moves=()):
        self.sq = {}
        for f, piece in enumerate('RNBQKBNR'):
            self.sq[(f, 0)] = piece
            self.sq[(f, 1)] = 'P'
            self.sq[(f, 6)] = 'p'
            self.sq[(f, 7)] = piece.lower()
        self.white = True
        for m in moves:
            self.play(m)

    @staticmethod
    def parse(m):
        return ((ord(m[0]) - 97, int(m[1]) - 1),
                (ord(m[2]) - 97, int(m[3]) - 1))

    def own(self, square):
        p = self.sq.get(square)
        return p is not None and p.isupper() == self.white

    def play(self, m):
        frm, to = self.parse(m)
        piece = self.sq.pop(frm)
        if piece in 'Kk' and abs(to[0] - frm[0]) == 2:
            rook_from = (7 if to[0] == 6 else 0, frm[1])
            rook_to = (5 if to[0] == 6 else 3, frm[1])
            self.sq[rook_to] = self.sq.pop(rook_from)
        if piece in 'Pp' and to[0] != frm[0] and to not in self.sq:
            del self.sq[(to[0], frm[1])]
        if len(m) == 5:
            piece = m[4].upper() if self.white else m[4]
        self.sq[to] = piece
        self.white = not self.white

    def plausible(self, m):
        """The move takes an own piece to a square without an own piece."""
        if len(m) not in (4, 5) or m == '0000':
            return False
        frm, to = self.parse(m)
        return self.own(frm) and not self.own(to)


def started(args=('--verbose',)):
    """An engine after the handshake."""
    e = Engine(args=args)
    e.send('uci')
    e.expect('uciok', 10)
    e.ready()
    return e


def analysis(line):
    """Whether line is an info line of the analysis (not currmove)."""
    return line.startswith('info depth') and ' currmove ' not in line


def bestmove(engine, timeout):
    line, _ = engine.expect('bestmove', timeout)
    return line.split()[1]


class UciTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.engine = Engine()
        cls.engine.send('uci')
        cls.engine.expect('uciok', 10)
        cls.engine.ready()

    @classmethod
    def tearDownClass(cls):
        cls.engine.close()

    def engine_for(self, strict):
        """The class's engine, or one started with --strict for this
        test."""
        if not strict:
            return self.engine
        e = started(('--verbose', '--strict'))
        self.addCleanup(e.close)
        return e

    def search(self, moves, go='go movetime 500', timeout=15):
        """Set up the position, search, check the move, return it."""
        e = self.engine
        e.send('position startpos moves ' + ' '.join(moves)
               if moves else 'position startpos')
        e.send(go)
        move = bestmove(e, timeout)
        self.assertTrue(Board(moves).plausible(move),
                        '%s after %s' % (move, ' '.join(moves)))
        return move

    def test_handshake(self):
        e = self.engine
        e.send('uci')
        _, before = e.expect('uciok', 10)
        self.assertIn('id name Psion Chess 2.13 (1985)', before)
        self.assertTrue(any(l.startswith('id author') for l in before))

    def test_movetime(self):
        moves = ['a2a3', 'h7h6', 'h2h3', 'a7a6']   # out of book
        self.engine.send('position startpos moves ' + ' '.join(moves))
        self.engine.ready()
        start = time.time()
        self.engine.send('go movetime 2000')
        move = bestmove(self.engine, 10)
        used = time.time() - start
        self.assertTrue(Board(moves).plausible(move), move)
        self.assertGreater(used, 1.0)
        self.assertLess(used, 2.5)

    def test_go_again(self):
        """A "go" without a new "position" searches the same position
        again, not the one after the move just played."""
        moves = ['a2a3', 'h7h6', 'h2h3', 'a7a6', 'b2b3']   # out of book
        self.search(moves)
        for _ in range(2):
            self.engine.send('go movetime 500')
            move = bestmove(self.engine, 15)
            self.assertTrue(Board(moves).plausible(move), move)

    def test_ucinewgame_go(self):
        """"ucinewgame" sets up the start position: a "go" right after it
        searches that."""
        self.search(['a2a3', 'h7h6', 'h2h3', 'a7a6', 'b2b3'])
        self.engine.send('ucinewgame')
        self.engine.send('go movetime 500')
        move = bestmove(self.engine, 15)
        self.assertTrue(Board().plausible(move), move)

    def test_clock(self):
        moves = ['b2b3', 'g7g6', 'g2g3', 'b7b6']
        self.engine.send('position startpos moves ' + ' '.join(moves))
        self.engine.ready()
        start = time.time()
        self.engine.send('go wtime 30000 btime 30000')
        move = bestmove(self.engine, 10)
        used = time.time() - start
        self.assertTrue(Board(moves).plausible(move), move)
        # at most twice the allocated time (or four times after a fail low)
        self.assertLess(used, 4 * 30000 / 30 / 1000 + 0.5)

    def test_move_overhead(self):
        e = self.engine
        e.send('uci')
        _, before = e.expect('uciok', 10)
        self.assertIn('option name Move Overhead type spin default 10 min 0 max 5000',
                      before)
        moves = ['b2b4', 'g7g5', 'g2g4', 'b7b5']
        try:
            # 2000 ms for the move minus 1500 ms overhead: 500 ms
            e.send('setoption name Move Overhead value 1500')
            e.send('position startpos moves ' + ' '.join(moves))
            e.ready()
            start = time.time()
            e.send('go movetime 2000')
            move = bestmove(e, 10)
            used = time.time() - start
            self.assertTrue(Board(moves).plausible(move), move)
            self.assertLess(used, 1.0)
            e.send('setoption name Move Overhead value -1')
            line, _ = e.expect('info string', 5)
            self.assertIn('Move Overhead must be 0 to 5000', line)
        finally:
            e.send('setoption name Move Overhead value 10')
            e.ready()

    def test_clock_buffer(self):
        e = self.engine
        e.send('uci')
        _, before = e.expect('uciok', 10)
        self.assertIn('option name Clock Buffer type spin default 100 min 0 max 5000',
                      before)
        moves = ['b2b4', 'g7g5', 'g2g4', 'b7b5']
        try:
            # all of the 2 s left for the last move, but 1.5 s kept as a
            # buffer: 0.5 s (1.5 s with the 3/4 cap alone)
            e.send('setoption name Clock Buffer value 1500')
            e.send('position startpos moves ' + ' '.join(moves))
            e.ready()
            start = time.time()
            e.send('go wtime 2000 btime 2000 movestogo 1')
            move = bestmove(e, 10)
            used = time.time() - start
            self.assertTrue(Board(moves).plausible(move), move)
            # Psion's own time management starts no new iteration after
            # half its target (0.25 s here): the port, faster than
            # psion-uci under DOSBox, can complete one and stop soon after.
            self.assertGreater(used, 0.2)
            self.assertLess(used, 1.0)
            e.send('setoption name Clock Buffer value -1')
            line, _ = e.expect('info string', 5)
            self.assertIn('Clock Buffer must be 0 to 5000', line)
        finally:
            e.send('setoption name Clock Buffer value 100')
            e.ready()

    def test_time_management_options(self):
        """The TM options of --tm-options (psion-uci's time-management.md):
        those
        of the time Psion's own time management is given with a clock
        (the target and the limit, in the adapter's diagnostics). Without
        --tm-options there are none."""
        e = self.engine
        e.send('uci')
        _, before = e.expect('uciok', 10)
        self.assertFalse(any('TM ' in l for l in before))
        # ignored, as an unknown option
        e.send('setoption name TM Max Share value 0')
        self.assertFalse(any(l.startswith('info string')
                             for l in e.silent(0.5)))

        def times(options, go='go wtime 120000 btime 120000'):
            """The options listed, and the target and limit (ms) Psion
            gets for the move after 1.a4 h5 with the options set."""
            with tempfile.TemporaryFile() as err:
                e = Engine(args=('--verbose', '--tm-options'), stderr=err)
                try:
                    e.send('uci')
                    _, listed = e.expect('uciok', 10)
                    for name, value in options:
                        e.send('setoption name TM %s value %d' % (name, value))
                    e.send('position startpos moves a2a4 h7h5')
                    e.ready()
                    e.send(go)
                    bestmove(e, 15)
                    e.send('quit')
                    self.assertEqual(e.proc.wait(10), 0)
                finally:
                    e.close()
                err.seek(0)
                text = err.read().decode('utf-8', 'replace')
            m = re.search(r"Psion's time management: target (\d+) ms, "
                          r"limit (\d+) ms", text)
            return listed, (int(m.group(1)), int(m.group(2))) if m else None

        listed, (target, limit) = times(())
        for line in ('option name TM Moves type spin default 30 min 1 max 200',
                     'option name TM Moves Sudden Death type spin default 60 min 1 max 200',
                     'option name TM Moves Slope type spin default 0 min 0 max 1000',
                     'option name TM Moves Min type spin default 1 min 1 max 200',
                     'option name TM Increment type spin default 75 min 0 max 100',
                     'option name TM Scale type spin default 100 min 50 max 200',
                     'option name TM Target type spin default 100 min 10 max 1000',
                     'option name TM Max Share type spin default 75 min 1 max 100'):
            self.assertIn(line, listed)
        self.assertEqual(sum('TM ' in l for l in listed), 8)
        self.assertGreater(target, 0)
        self.assertGreater(limit, target)
        # half the target
        _, (t, _) = times((('Target', 50),))
        self.assertAlmostEqual(t, target / 2, delta=10)
        # twice the moves to go in sudden death: half the time
        _, (t, _) = times((('Moves Sudden Death', 120),))
        self.assertAlmostEqual(t, target / 2, delta=10)
        # a small share of the clock left for the limit (1% of 10 s)
        short = 'go wtime 10000 btime 10000'
        _, (_, h0) = times((), short)
        _, (_, h) = times((('Max Share', 1),), short)
        self.assertLess(h, h0)
        # movetime: no clock, no time management of Psion's own
        _, own = times((('Target', 50),), 'go movetime 500')
        self.assertIsNone(own)
        e = Engine(args=('--tm-options',))
        try:
            e.send('uci')
            e.expect('uciok', 10)
            e.send('setoption name TM Max Share value 0')
            line, _ = e.expect('info string', 5)
            self.assertIn('TM Max Share must be 1 to 100', line)
        finally:
            e.close()

    def test_infinite_and_stop(self):
        e = self.engine
        moves = ['a2a4', 'h7h5', 'h2h4', 'a7a5']
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go infinite')
        self.assertEqual([l for l in e.silent(3) if not l.startswith('info ')],
                         [])
        e.send('isready')       # must be answered during a search
        e.expect('readyok', 1)
        e.send('stop')
        move = bestmove(e, 2)
        self.assertTrue(Board(moves).plausible(move), move)

    def test_infinite_book_move(self):
        """A move Psion plays at once (here from its book) during go
        infinite: its line comes at once, with the time it took, the
        bestmove only after stop."""
        e = self.engine
        moves = ['e2e4', 'e7e5', 'g1f3', 'b8c6', 'f1c4', 'g8f6']
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go infinite')
        lines = e.silent(2)
        self.assertEqual(len(lines), 1, lines)
        info = lines[0].split()
        self.assertEqual(info[:2], ['info', 'depth'], lines)
        self.assertLess(int(info[info.index('time') + 1]), 1000, lines)
        move = info[info.index('pv') + 1]
        self.assertTrue(Board(moves).plausible(move), move)
        e.send('stop')
        line, before = e.expect('bestmove', 2)
        self.assertEqual(before, [])
        # With the book's reply as the move to ponder on.
        self.assertRegex(line, '^bestmove %s ponder [a-h][1-8][a-h][1-8]$'
                         % move)

    def test_stop_for_waiting_go(self):
        """A "stop" after a waiting "go" stops that search, not the one
        before it."""
        e = self.engine
        first = ['a2a4', 'h7h5', 'h2h4', 'a7a5']
        second = first + ['b2b3']
        e.send('position startpos moves ' + ' '.join(first))
        e.send('go infinite')
        e.silent(2)
        # All at once: the second "stop" comes before the first search has
        # sent its bestmove.
        e.send('stop')
        e.send('position startpos moves ' + ' '.join(second))
        e.send('go infinite')
        e.send('stop')
        move = bestmove(e, 5)
        self.assertTrue(Board(first).plausible(move), move)
        move = bestmove(e, 10)
        self.assertTrue(Board(second).plausible(move), move)

    def test_go_without_stop(self):
        """A "go" during a search, before its bestmove or a "stop", is
        against the protocol and ignored (with a "position" before it,
        which waits): the "stop" after it ends the running search."""
        e = self.engine
        first = ['a2a4', 'h7h5', 'h2h4', 'a7a5']
        e.send('position startpos moves ' + ' '.join(first))
        e.send('go infinite')
        e.silent(2)
        e.send('position startpos moves ' + ' '.join(first + ['b2b3']))
        e.send('go infinite')
        line, _ = e.expect('info string', 2)
        self.assertIn('go ignored: a search is running', line)
        e.send('stop')
        move = bestmove(e, 5)
        self.assertTrue(Board(first).plausible(move), move)
        self.assertEqual([l for l in e.silent(2) if not l.startswith('info ')],
                         [])
        # The same for a search with a limit.
        e.send('position startpos moves ' + ' '.join(first))
        e.send('go movetime 100000')
        e.silent(2)
        e.send('go movetime 100000')
        line, _ = e.expect('info string', 2)
        self.assertIn('go ignored: a search is running', line)
        start = time.time()
        e.send('stop')
        move = bestmove(e, 5)
        self.assertLess(time.time() - start, 2)
        self.assertTrue(Board(first).plausible(move), move)
        # A second "go" after "stop": the first waits, the second is
        # ignored, and the next "stop" is for the first.
        e.send('go infinite')
        e.silent(1)
        e.send('stop')
        e.send('go infinite')
        e.send('go infinite')
        # The two "go" may come while the stopped search is still ending
        # (as always in psion-uci, where Psion takes a moment to play its
        # move): bestmove after "go ignored". Or, the port being fast,
        # after it has ended: the first then starts the next search, the
        # second is ignored during it, and bestmove comes first.
        line, before = e.expect('info string go ignored', 5)
        if not any(l.startswith('bestmove') for l in before):
            bestmove(e, 5)
        e.silent(1)
        e.send('stop')
        bestmove(e, 5)
        self.assertEqual([l for l in e.silent(2) if not l.startswith('info ')],
                         [])

    def test_ponder(self):
        e = self.engine
        moves = ['a2a4', 'h7h5', 'h2h4', 'a7a5', 'b1c3']
        clock = ' wtime 30000 btime 30000'
        # ponderhit: then a search with the time for the move, T = 1 s:
        # Psion moves by its hard limit 3 T, counted from the ponderhit
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go ponder' + clock)
        self.assertEqual([l for l in e.silent(2) if not l.startswith('info ')],
                         [])
        start = time.time()
        e.send('ponderhit')
        move = bestmove(e, 10)
        self.assertTrue(Board(moves).plausible(move), move)
        self.assertLess(time.time() - start, 3 * 30000 / 30 / 1000 + 0.5)
        # stop (the opponent played another move), then that move
        e.send('position startpos moves ' + ' '.join(moves[:-1] + ['g1f3']))
        e.send('go ponder' + clock)
        e.silent(1)
        e.send('stop')
        bestmove(e, 2)
        moves = moves[:-1] + ['b1a3']
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go movetime 500')
        move = bestmove(e, 10)
        self.assertTrue(Board(moves).plausible(move), move)
        # stop before the search has started
        e.send('position startpos moves ' + ' '.join(moves + [move, 'g1f3']))
        e.send('go ponder' + clock)
        e.send('stop')
        bestmove(e, 2)
        # As Polyglot after a ponder miss: stop, and at once the move
        # played and go, before the bestmove for the stop. Both searches
        # answer, the second for the new position.
        moves = moves + [move, 'd2d4']
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go ponder' + clock)
        e.silent(1)
        e.send('stop')
        moves = moves[:-1] + ['e2e4']
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go movetime 500')
        bestmove(e, 2)
        move = bestmove(e, 10)
        self.assertTrue(Board(moves).plausible(move), move)

    def test_info(self):
        """Psion's analysis (read from its memory) is reported as info lines."""
        e = self.engine
        moves = ['g2g4', 'a7a6', 'h2h4', 'h7h6']    # out of Psion's book
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go movetime 3000')
        line, before = e.expect('bestmove', 15)
        infos = [l.split() for l in before if analysis(l)]
        self.assertTrue(infos, before)
        # The selective depth, after the depth: the deepest ply searched,
        # so at least the depth, and it only grows during a search.
        # Without it the rest is checked as before.
        seldepth = 0
        for i, info in enumerate(infos):
            self.assertEqual(info[3], 'seldepth', info)
            self.assertGreaterEqual(int(info[4]), int(info[2]), info)
            self.assertGreaterEqual(int(info[4]), seldepth, info)
            seldepth = int(info[4])
            infos[i] = info[:3] + info[5:]
        # The node count, after the time: it only grows during a search,
        # and nps goes with it. Without it the rest is checked as before.
        nodes = []
        for i, info in enumerate(infos):
            self.assertEqual(info[3:6:2], ['time', 'nodes'], info)
            self.assertEqual(info[7], 'nps', info)
            nodes.append(int(info[6]))
            time = int(info[4])
            if time > 0:
                self.assertAlmostEqual(int(info[8]), nodes[-1] * 1000 / time,
                                       delta=1, msg=info)
            infos[i] = info[:5] + info[9:]
        self.assertGreater(nodes[0], 0, infos)
        self.assertEqual(nodes, sorted(nodes), nodes)
        # The last pv starts with the move played: if Psion did not
        # display its line, a line with the move alone and the last score
        # as a lower bound says so much.
        self.assertEqual(infos[-1][infos[-1].index('pv') + 1],
                         line.split()[1], infos)
        self.check_fail_lows(infos)
        if 'lowerbound' in infos[-1]:
            bound = infos.pop()
            self.assertTrue(infos, before)
            self.assertEqual(bound[:2] + bound[3:4] + bound[5:8],
                             infos[-1][:2] + infos[-1][3:4] + infos[-1][5:8],
                             bound)
            self.assertEqual(bound[8:10], ['lowerbound', 'pv'], bound)
            self.assertEqual(len(bound), 11, bound)
        elif 'upperbound' in infos[-1]:
            self.check_upperbound(infos)
        self.assertTrue(infos, before)
        depth = 0
        for info in infos:
            self.assertEqual(info[:2], ['info', 'depth'], info)
            self.assertEqual(info[3], 'time', info)
            self.assertEqual(info[5], 'score', info)
            self.assertIn(info[6], ('cp', 'mate'), info)
            int(info[7])
            self.assertEqual(info[8], 'pv', info)
            pv = info[9:]
            self.assertTrue(pv, info)
            self.assertTrue(Board(moves).plausible(pv[0]), info)
            # the depth: that of Psion's iteration, 2 to 14 (see
            # IterationDepth), and it only grows during a search
            self.assertIn(int(info[2]), range(2, 15), info)
            self.assertGreaterEqual(int(info[2]), depth, info)
            depth = int(info[2])
        self.assertTrue(Board(moves).plausible(line.split()[1]), line)

    def check_fail_lows(self, infos):
        """The lines of root fail lows and fail highs during the search,
        before the last line (or the last line too, when the end of the
        search repeats it): the move alone, from the iteration of the line
        before or a later one. A fail low gives the move of the line before
        with at most the window's lower end (20 units below the score of
        that line, from an earlier iteration); a fail high the move that
        reached the window's upper end (at most 40 units above that score),
        at least that. They are checked and removed; seldepth and nodes
        removed."""
        def bound(info):
            return 'upperbound' in info or 'lowerbound' in info
        last = infos[-1:]
        if (len(infos) >= 2 and bound(infos[-1]) and
                infos[-1][:3] + infos[-1][5:] == infos[-2][:3] + infos[-2][5:]):
            infos.pop()  # the end of the search shows it again
            last = []
        lines = []
        for info in infos[:len(infos) - len(last)]:
            if not bound(info):
                lines.append(info)
                continue
            self.assertTrue(lines, infos)
            line = lines[-1]
            self.assertEqual(info[6], 'cp', info)
            self.assertEqual(info[9], 'pv', info)
            self.assertEqual(len(info), 11, info)
            if info[8] == 'upperbound':
                self.assertIn(int(info[2]) - int(line[2]), (1, 2),
                              (line, info))
                self.assertIn(int(line[7]) - int(info[7]), (83, 84),
                              (line, info))
                self.assertEqual(info[10], line[9], (line, info))
            else:
                self.assertEqual(info[8], 'lowerbound', info)
                self.assertIn(int(info[2]) - int(line[2]), (0, 1, 2),
                              (line, info))
                self.assertIn(int(info[7]) - int(line[7]), range(1, 168),
                              (line, info))
        infos[:] = lines + last

    def check_upperbound(self, infos):
        """The last info line, stopped below the window: the move alone,
        from the next iteration, at most the window's lower end (20 units
        below the last score); seldepth and nodes removed."""
        bound = infos.pop()
        self.assertTrue(infos)
        last = infos[-1]
        self.assertIn(int(bound[2]) - int(last[2]), (1, 2), (last, bound))
        self.assertEqual(bound[6], 'cp', bound)
        self.assertIn(int(last[7]) - int(bound[7]), (83, 84), (last, bound))
        self.assertEqual(bound[8:10], ['upperbound', 'pv'], bound)
        self.assertEqual(len(bound), 11, bound)
        self.assertEqual(bound[10], last[9], (last, bound))

    def test_info_upperbound(self):
        """Stopped while the move played is below the window: here the
        root fails low at depth 6 and the search again takes many
        thousands of nodes. The fail low gets an info line at once."""
        e = self.engine
        e.send('position fen 8/1k2Q3/6BP/6p1/2P5/6K1/4p2P/8 b - - 1 69')
        e.ready()
        e.send('go nodes 15000')
        line, before = e.expect('bestmove', 30)
        infos = [l.split() for l in before if analysis(l)]
        for i, info in enumerate(infos):
            infos[i] = info[:3] + info[5:7] + info[11:]  # no seldepth, nodes
        self.assertIn('upperbound', infos[-1], before)
        # The fail low is reported when it comes, and again at the end.
        self.assertEqual(sum('upperbound' in i for i in infos), 2, before)
        self.check_fail_lows(infos)
        self.assertNotIn('upperbound', str(infos), before)
        self.assertEqual(line.split()[1], infos[-1][9], line)

    def test_info_lowerbound(self):
        """A root fail high gets an info line at once: the move that
        reached the window's upper end, with that as a lower bound. Here
        (WAC.001) Nf6-e8 fails high at depth 4 after about 3,400 nodes and
        its search again shows its line after about 6,000; stopped in
        between, Psion plays it."""
        e = self.engine
        e.send('position fen 2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/'
               'R4RK1 w - - 0 1')
        e.ready()
        e.send('go nodes 4500')
        line, before = e.expect('bestmove', 30)
        self.assertEqual(line.split(), ['bestmove', 'f6e8'], before)
        infos = [l.split() for l in before if analysis(l)]
        for i, info in enumerate(infos):
            infos[i] = info[:3] + info[5:7] + info[11:]  # no seldepth, nodes
        self.assertEqual(sum('lowerbound' in i for i in infos), 2, before)
        self.assertEqual(infos[-1][2], '4', before)
        self.assertEqual(infos[-1][8:], ['lowerbound', 'pv', 'f6e8'], before)
        self.check_fail_lows(infos)
        self.assertNotIn('lowerbound', str(infos), before)

    def test_info_book_move(self):
        """A book move gets an info line too: depth 1, 1 node, the move."""
        e = self.engine
        e.send('position startpos')
        e.send('go movetime 2000')
        line, before = e.expect('bestmove', 15)
        infos = [l.split() for l in before if analysis(l)]
        self.assertEqual(len(infos), 1, before)
        self.assertEqual(infos[0][:4] + infos[0][5:],
                         ['info', 'depth', '1', 'time', 'nodes', '1', 'pv',
                          line.split()[1]], infos)
        int(infos[0][4])

    def test_info_mate(self):
        e = self.engine
        # Legal's mate: 1. Bxf7+ Ke7 2. Nd5#
        moves = ['e2e4', 'e7e5', 'g1f3', 'd7d6', 'f1c4', 'c8g4', 'b1c3',
                 'g7g6', 'f3e5', 'g4d1']
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go movetime 2000')
        line, before = e.expect('bestmove', 30)
        self.assertEqual(line.split()[:2], ['bestmove', 'c4f7'])
        self.assertIn('depth 2 seldepth 3',
                      ' '.join(l for l in before if l.startswith('info ')))
        self.assertIn('score mate 2 pv c4f7 e8e7 c3d5',
                      ' '.join(l for l in before if l.startswith('info ')))

    def test_locked_pawn_ending(self):
        """Every move of Black's king repeats a position, so Psion searches
        nothing below the root and never reads the keyboard: at level
        Infinite it would not move (docs/bugs.md, bug 5). The search is
        complete at once: with a movetime the move comes at once, with
        go infinite after stop."""
        e = self.engine
        moves = (
        'e2e4 c7c6 d2d4 g7g6 b1c3 d7d5 h2h3 h7h5 g1f3 f8g7 c1f4 d5e4 c3e4 '
        'c8f5 e4g3 e7e6 g3f5 e6f5 d1e2 g8e7 e1c1 d8d5 d1e1 g7f6 e2c4 b8d7 '
        'c4d5 c6d5 f1b5 a7a6 b5d3 a8c8 c2c3 e8g8 e1e2 e7c6 d3c2 f8e8 h1e1 '
        'e8e2 e1e2 b7b5 a2a3 d7b6 f3e5 f6e5 f4e5 c8e8 c2d3 c6e5 e2e5 e8e5 '
        'd4e5 b6c4 d3c4 d5c4 c1c2 g6g5 b2b4 f5f4 c2d2 g8g7 g2g4 h5h4 d2e2 '
        'f7f6 e5f6 g7f6 f2f3 f6e5 e2d2 e5d5 d2e2 a6a5 e2d2 a5a4 d2e2 d5d6 '
        'e2d2 d6e6 d2e2 e6d7 e2d2 d7d6 d2e2 d6e6 e2d2 e6e7 d2e2 e7f7 e2d2 '
        'f7g6 d2e2 g6h6 e2d2 h6h7 d2e2 h7g6 e2d1 g6g7 d1e2 g7f8 e2d1 f8e8 '
        'd1d2 e8d7 d2d1 d7c7 d1d2 c7b6 d2e2 b6b7 e2f2 b7c7 f2e1 c7c8 e1d2 '
        'c8b7 d2d1 b7b8 d1e2 b8a8 e2d2 a8a7 d2e1 a7a6 e1d2 ').split()
        e.send('ucinewgame')
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go movetime 100')
        line, before = e.expect('bestmove', 30)
        move = line.split()[1]
        self.assertTrue(Board(moves).plausible(move), move)
        start = time.monotonic()
        e.send('go movetime 5000')
        line, before = e.expect('bestmove', 30)
        self.assertLess(time.monotonic() - start, 1.0)
        self.assertTrue(Board(moves).plausible(line.split()[1]), line)
        e.send('go infinite')
        self.assertFalse(any(l.startswith('bestmove')
                             for l in e.silent(1.5)))
        e.send('stop')
        line, before = e.expect('bestmove', 5)
        self.assertTrue(Board(moves).plausible(line.split()[1]), line)

    def test_repetition_after_reply(self):
        """From a match: Black, in check, can play Kf7, which repeats a
        position, or Ke7, after which Rb7+ does. Psion scores Kf7 a draw,
        and Ke7 too after Rb7+ alone, so it again searches nothing deeper
        and, at level Infinite, would not move."""
        e = self.engine
        moves = (
        'd2d4 f7f5 b1c3 d7d5 c1f4 c7c6 e2e3 g8f6 g1f3 e7e6 f1d3 f8e7 h2h3 '
        'e8g8 c3e2 b7b6 c2c3 f6e4 e1g1 c8b7 d1c2 b8d7 c3c4 a8c8 e2c3 h7h6 '
        'a2a3 f8f7 f1e1 a7a5 a1c1 d8f8 f3e5 d7e5 f4e5 e7d6 e1d1 d6e5 d4e5 '
        'f8e7 d3e2 e7h4 c3e4 f5e4 e2g4 c8e8 d1d2 h6h5 g4d1 e8f8 b2b3 c6c5 '
        'c4d5 e6d5 b3b4 a5b4 a3b4 c5c4 c1a1 h4g5 c2b2 b6b5 a1a5 b7c6 a5a6 '
        'f7c7 d1c2 f8e8 a6c6 c7c6 d2d5 c6e6 b2d4 e6e5 d4e4 g5f6 e4h7 g8f7 '
        'd5d4 f7e6 d4f4 f6h6 h7h6 g7h6 g2g4 h5g4 h3g4 e5g5 f2f3 e8d8 c2f5 '
        'e6f6 f5d7 f6e7 d7f5 d8d1 g1f2 d1d2 f2e1 d2b2 f4e4 e7f7 f3f4 g5g7 '
        'e4e6 h6h5 g4g5 b2b4 e6h6 b4b2 h6h5 b5b4 h5h6 c4c3 h6b6 f7e8 b6b8 '
        'e8e7 b8b7 e7f8 b7b8 f8f7 f5e4 f7e6 b8b6 e6e7 b6b7 e7f8 b7b8 f8f7 '
        'b8b7 f7f8 b7b8 ').split()
        e.send('ucinewgame')
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go wtime 2716 btime 2894 winc 100 binc 100')
        line, before = e.expect('bestmove', 30)
        move = line.split()[1]
        self.assertIn(move, ('f8f7', 'f8e7'))

    def test_fen_castling_rights(self):
        # Castling with the right, and refused without.
        fen = 'r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w Kq - 0 1 moves '
        self.fen_search(fen + 'e1g1 e8c8')
        e = self.engine
        e.send('position fen ' + fen + 'e1c1')
        e.send('go movetime 500')
        line, before = e.expect('bestmove', 30)
        self.assertEqual(line, 'bestmove 0000')
        self.assertIn('info string Illegal move e1c1', before)

    def test_move_after_mate(self):
        # Refused at once, always with the same message (it used to take
        # 5 s, with one of two messages).
        e = self.engine
        start = time.time()
        e.send('position startpos moves f2f3 e7e5 g2g4 d8h4 a2a4')
        e.send('go movetime 500')
        line, before = e.expect('bestmove', 30)
        self.assertEqual(line, 'bestmove 0000')
        self.assertIn('info string Illegal move a2a4 (checkmate)', before)
        self.assertLess(time.time() - start, 2)
        # The engine still plays.
        e.send('position startpos moves e2e4')
        e.send('go movetime 300')
        line, _ = e.expect('bestmove', 30)
        self.assertNotEqual(line, 'bestmove 0000')

    def test_draw_during_entry(self):
        # With --strict Psion ends the game at the threefold repetition
        # (ply 8) and takes no more moves: reported as soon as it shows
        # DRAW, not after the retries (20 s). By default the engine takes
        # them, says the game is drawn by the rules, and plays on (a draw
        # by repetition ends a game only when claimed: docs/bugs.md, 8).
        e = self.engine_for(True)
        start = time.time()
        e.send('position startpos moves ' + 'g1f3 b8c6 f3g1 c6b8 ' * 4)
        e.send('go movetime 500')
        line, before = e.expect('bestmove', 30)
        self.assertEqual(line, 'bestmove 0000')
        self.assertIn('info string Psion does not accept g1f3: game over '
                      '(Psion shows DRAW)', before)
        self.assertLess(time.time() - start, 10)
        e = self.engine
        e.send('position startpos moves ' + 'g1f3 b8c6 f3g1 c6b8 ' * 4)
        e.send('go movetime 500')
        line, before = e.expect('bestmove', 30)
        self.assertNotEqual(line, 'bestmove 0000')
        self.assertIn('info string Draw by the rules (threefold repetition)', before)
        e.send('position startpos moves e2e4')
        e.send('go movetime 300')
        line, _ = e.expect('bestmove', 30)
        self.assertNotEqual(line, 'bestmove 0000')

    def test_fifty_move_rule_during_entry(self):
        # 1. e4 e5 and 110 plies without a capture or pawn move (and no
        # repetition): with --strict Psion ends the game at the fifty-move
        # rule (ply 102) and takes no more moves, which is reported at once.
        moves = (
            'e2e4 e7e5 d1h5 f8e7 e1d1 g8h6 h5f5 e7f6 g1f3 b8c6 f5g5 f6e7 b1c3 '
            'e7f6 c3e2 h6g8 g5g3 e8e7 f3d4 g8h6 d1e1 h8g8 g3g5 a8b8 d4f3 d8f8 '
            'g5f4 c6d4 e1d1 d4c6 f4e3 c6b4 e3f4 e7e8 e2c3 g8h8 f3g5 b8a8 f4f3 '
            'h6g4 f3h3 f8e7 h3f3 a8b8 f1a6 b4d5 a6c4 d5b4 h1e1 h8g8 c3e2 e7d6 '
            'e2g1 d6e7 f3a3 b4a6 c4b5 e7e6 b5a4 g4h6 a3e3 b8a8 g1f3 g8h8 e1h1 '
            'h6g8 a1b1 g8h6 e3b6 a8b8 b6b3 e6c4 b3b6 c4c5 b6b4 c5c4 b4c5 h6g8 '
            'g5e6 c4b4 c5a5 g8h6 b1a1 f6g5 f3g1 b4a3 a5d5 a6b4 d5c5 b4a6 e6f4 '
            'a6b4 g1e2 b4d3 f4h3 h6f5 e2f4 f5h4 c5c6 g5d8 a4b5 a3b3 c6b6 b8a8 '
            'h3g5 h8g8 g5h3 b3c3 f4e6 h4g6 e6d4 d8f6').split()
        e = self.engine_for(True)
        start = time.time()
        e.send('position startpos moves ' + ' '.join(moves))
        e.send('go movetime 500')
        line, before = e.expect('bestmove', 60)
        self.assertEqual(line, 'bestmove 0000')
        self.assertIn('info string Psion does not accept %s: game over '
                      '(Psion shows DRAW)' % moves[102], before)
        self.assertLess(time.time() - start, 20)

    def test_fifty_move_rule_after_fen(self):
        # Psion's fifty-move count starts from the FEN's halfmove clock (90):
        # set up with castling rights (from the start position, not an
        # empty board), it searches after 9 reversible plies and ends the
        # game after 10. With --strict it starts at 0, as set-up mode
        # (psion-uci): after 99 plies and 100.
        fen = ('r1bqk2r/pppppppp/2n2n2/8/8/2N2N2/PPPPPPPP/R1BQK2R w KQkq - '
               '90 1')
        moves = (
            'h1f1 h8g8 c3d5 c6a5 d5f4 g8f8 f4h5 f8g8 f1g1 f6e4 h5f4 g8h8 f4h5 '
            'a8b8 h5f4 e4g3 f4h3 e8f8 h3f4 h8g8 f4d5 a5b3 d5e3 b3d4 g1f1 d4b3 '
            'f1h1 b8a8 h1f1 b3a5 a1b1 a5c4 e3g4 d8e8 g4e5 g3f5 f1h1 g8h8 e5c6 '
            'c4b6 f3g1 f5d6 c6e5 e8d8 e5c4 d6e4 c4e5 f8e8 e1f1 b6d5 e5c4 h8g8 '
            'g1h3 d5b4 f1e1 a8b8 h3g5 e4g3 c4e5 g3e4 e5d3 e4d6 d3f4 b4a6 f4d3 '
            'd6b5 d3b4 a6c5 b4a6 e8f8 g5h3 b5c3 b1a1 c5b3 h3f4 c3d5 f4h5 g8h8 '
            'e1f1 b3c5 h5f6 d8e8 h1g1 d5c3 f6g8 c3e4 a1b1 e8d8 f1e1 c5e6 a6b4 '
            'e6d4 g8h6 e4f6 b4d3 d4e6 h6g8 f8e8 d3f4 e6f8').split()
        for strict, plies, why in ((False, 10, 'fifty-move rule'),
                                   (True, 100, 'Psion shows DRAW')):
            e = self.engine_for(strict)
            e.send('position fen %s moves %s'
                   % (fen, ' '.join(moves[:plies - 1])))
            e.send('go movetime 300')
            line, _ = e.expect('bestmove', 60)
            self.assertNotEqual(line, 'bestmove 0000')
            e.send('position fen %s moves %s'
                   % (fen, ' '.join(moves[:plies])))
            e.send('go movetime 300')
            line, before = e.expect('bestmove', 60)
            # By default the engine plays on (bug 8), with --strict not.
            self.assertEqual(line == 'bestmove 0000', strict)
            self.assertIn('info string %s (%s)'
                          % ('Game over' if strict else 'Draw by the rules',
                             why), before)

    def test_insufficient_material(self):
        # A lone bishop against a bare king: by the rules the game is
        # drawn, which the engine says, and plays on (bug 8). With --strict
        # Psion plays on too, as in psion-uci, without a word.
        fen = '8/8/4k3/8/8/3KB3/8/8 w - - 0 1'
        for strict in (False, True):
            e = self.engine_for(strict)
            e.send('position fen ' + fen)
            e.send('go movetime 300')
            line, before = e.expect('bestmove', 30)
            self.assertNotEqual(line, 'bestmove 0000')
            if not strict:
                self.assertIn('info string Draw by the rules (insufficient '
                              'material)', before)

    def test_searchmoves(self):
        # The move is one of those given (a promotion's piece too); an
        # illegal one is reported and left out. With --strict searchmoves
        # is ignored, as in psion-uci.
        cases = [
            ('position startpos', 'a2a3 h2h4', {'a2a3', 'h2h4'}),
            ('position startpos moves e2e4 e7e5', 'e1e2', {'e1e2'}),
            ('position fen 8/P7/8/8/8/8/6k1/K7 w - - 0 1', 'a7a8n',
             {'a7a8n'}),
            ('position fen 8/P7/8/8/8/8/6k1/K7 w - - 0 1', 'a7a8r a7a8b',
             {'a7a8r', 'a7a8b'}),
        ]
        e = self.engine
        for pos, given, allowed in cases:
            e.send(pos)
            e.send('go depth 4 searchmoves ' + given)
            line, _ = e.expect('bestmove', 30)
            self.assertIn(line.split()[1], allowed, (pos, given, line))
        e.send('position startpos')
        e.send('go depth 2 searchmoves e2e5 g1h3')
        line, before = e.expect('bestmove', 30)
        self.assertIn('info string searchmoves: e2e5 is not legal', before)
        self.assertEqual(line.split()[1], 'g1h3')
        e = self.engine_for(True)
        e.send('position startpos moves e2e4 e7e5')
        e.send('go depth 4 searchmoves e1e2')
        line, _ = e.expect('bestmove', 30)
        self.assertNotEqual(line.split()[1], 'e1e2')

    def test_currmove(self):
        # Once a search has run for a second, the root move searched, with
        # its number in the iteration. With --strict none, as in psion-uci.
        fen = ('r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N2N2/PP2BPPP/R2QKB1R w '
               'KQ - 0 9')
        pattern = re.compile(r'info depth (\d+) currmove ([a-h][1-8]){2}[qrbn]?'
                             r' currmovenumber (\d+)$')
        for strict in (False, True):
            e = self.engine_for(strict)
            e.send('position fen ' + fen)
            e.send('go movetime 2500')
            _, before = e.expect('bestmove', 30)
            current = [l for l in before if ' currmove ' in l]
            if strict:
                self.assertEqual(current, [])
                continue
            self.assertTrue(current, before)
            for l in current:
                m = pattern.match(l)
                self.assertTrue(m, l)
                self.assertGreaterEqual(int(m.group(3)), 1, l)

    def test_book_after_fen(self):
        # A FEN of a book position (1. e4 e5 2. Nf3 Nc6, with and without
        # an en passant square after 1. e4) gets a book move: a line of
        # one node. With --strict Psion does not use its book after a FEN.
        fens = ['r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq '
                '- 2 3',
                'rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1',
                'rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1']
        for strict in (False, True):
            e = self.engine_for(strict)
            for fen in fens:
                e.send('position fen ' + fen)
                e.send('go wtime 60000 btime 60000')
                line, before = e.expect('bestmove', 30)
                book = [l for l in before if l.startswith('info depth 1 ')
                        and ' nodes 1 ' in l]
                if strict:
                    self.assertEqual(book, [], (fen, before))
                else:
                    self.assertEqual(len(book), 1, (fen, before))
                    self.assertEqual(book[0].split()[-1], line.split()[1])

    def test_fen_as_moves(self):
        # A FEN searches as the same position reached by moves, given its
        # move number (Psion's set-up mode takes every position as at move
        # 11, without its opening term): here the last moves are pawn
        # moves, so the game's history cannot repeat in the search. With
        # --strict they differ, as in psion-uci.
        by_moves = 'position startpos moves a2a3 h7h6 b2b4 g7g5 c2c4 f7f5'
        fen = ('position fen rnbqkbnr/ppppp3/7p/5pp1/1PP5/P7/3PPPPP/RNBQKBNR '
               'w KQkq - 0 4')
        for strict in (False, True):
            e = self.engine_for(strict)
            out = []
            for pos in (by_moves, fen):
                e.send(pos)
                e.send('go depth 6')
                line, before = e.expect('bestmove', 60)
                out.append([re.sub(r' (time|nps) \d+', '', l)
                            for l in before if analysis(l)]
                           + [line])
            if strict:
                self.assertNotEqual(out[0], out[1])
            else:
                self.assertEqual(out[0], out[1])

    def test_own_book(self):
        # OwnBook (on by default): off, Psion searches in the book's
        # positions too, also after a FEN that is in the book.
        e = self.engine
        e.send('uci')
        _, before = e.expect('uciok', 10)
        self.assertIn('option name OwnBook type check default true', before)
        fen = ('position fen r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/'
               'RNBQKB1R w KQkq - 2 3')
        try:
            for own, pos in (('true', 'position startpos'),
                             ('false', 'position startpos'),
                             ('false', fen), ('true', fen)):
                e.send('setoption name OwnBook value ' + own)
                e.send(pos)
                e.send('go wtime 60000 btime 60000')
                _, before = e.expect('bestmove', 30)
                book = [l for l in before
                        if l.startswith('info depth 1 ') and ' nodes 1 ' in l]
                self.assertEqual(len(book), 1 if own == 'true' else 0,
                                 (own, pos, before))
            e.send('setoption name OwnBook value maybe')
            line, _ = e.expect('info string OwnBook', 10)
        finally:
            e.send('setoption name OwnBook value true')

    def test_ponder_after_book_move(self):
        # A book move has no line; the move to ponder on is the book's
        # reply (a legal move after it). With --strict there is none, as
        # in psion-uci.
        for strict in (False, True):
            e = self.engine_for(strict)
            e.send('position startpos moves e2e4 c7c5')
            e.send('go wtime 60000 btime 60000')
            line, _ = e.expect('bestmove', 30)
            t = line.split()
            if strict:
                self.assertEqual(len(t), 2, line)
            else:
                self.assertEqual(t[2], 'ponder', line)
                moves = ['e2e4', 'c7c5', t[1]]
                self.assertTrue(Board(moves).plausible(t[3]), line)

    def test_repetition_with_en_passant(self):
        # docs/bugs.md, bug 1 (a game of the CCRL gauntlet of v4.2.1): the
        # position after e2e4, where Black can take en passant, is not the
        # same by the rules as when it comes back without that right.
        # Psion counts it the third time after two rounds of the kings;
        # by the rules it is the second. With --strict Psion ends the
        # game as psion-uci; by default the engine plays on, and the
        # rules end it a round later.
        fen = '8/8/8/8/5p2/8/4P3/K6k w - - 0 1'
        rounds = ['h1h2 a1a2 h2h1 a2a1'] * 3
        for strict, n, drawn in ((True, 2, True), (False, 2, False),
                                 (False, 3, True)):
            e = self.engine_for(strict)
            e.send('position fen %s moves e2e4 %s'
                   % (fen, ' '.join(rounds[:n])))
            e.send('go depth 3')
            line, before = e.expect('bestmove', 60)
            # Drawn, by default the engine plays on (bug 8).
            self.assertEqual(line == 'bestmove 0000', drawn and strict)
            if drawn:
                self.assertIn('info string Game over (Psion shows DRAW)'
                              if strict else 'info string Draw by the rules '
                              '(threefold repetition)', before)

    def fen_search(self, fen, timeout=30):
        """Set up the FEN position, search; return the move and the lines
        before it."""
        e = self.engine
        e.send('position fen ' + fen)
        e.send('go movetime 1000')
        line, before = e.expect('bestmove', timeout)
        self.assertNotIn('info string', ' '.join(before))
        return line.split()[1], before

    def test_fen(self):
        # Mate in one, for either side to move: the position must have
        # been set up right.
        self.assertEqual(
            self.fen_search('6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1')[0], 'a1a8')
        self.assertEqual(
            self.fen_search('r5k1/8/8/8/8/8/5PPP/6K1 b - - 0 1')[0], 'a8a1')
        # Moves after the FEN (a mate in one again), then the start
        # position again
        self.assertEqual(self.fen_search(
            '6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1 moves a1b1 g8h8')[0], 'b1b8')
        self.search(['e2e4'])

    def test_fen_en_passant(self):
        # White has just played d2d4: c4d3 takes en passant.
        move, _ = self.fen_search('4k3/8/8/8/2pP4/8/8/4K3 b - d3 0 1'
                                  ' moves c4d3 e1f2')
        self.assertTrue(move[:2] in ('d3', 'e8') and len(move) >= 4, move)

    def test_start_fen(self):
        e = self.engine
        e.send('position fen rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR'
               ' w KQkq - 0 1 moves d2d4')
        e.send('go movetime 500')
        move = bestmove(e, 15)
        self.assertTrue(Board(['d2d4']).plausible(move), move)

    def test_invalid_move(self):
        e = self.engine
        e.send('position startpos moves e2e4 nonsense')
        e.send('go movetime 500')
        line, before = e.expect('bestmove', 5)
        self.assertEqual(line, 'bestmove 0000')
        self.assertIn('info string Invalid move nonsense', before)

    def test_takeback_and_new_game(self):
        line = ['e2e4', 'e7e5', 'g1f3', 'b8c6', 'f1b5', 'a7a6']
        self.search(line)
        self.search(line[:4])                 # takes back
        self.search(['d2d4', 'd7d5', 'c2c4'])  # diverges: all taken back
        self.engine.send('ucinewgame')
        self.search([])

    def test_en_passant_and_castling(self):
        self.search([
            'e2e4', 'd7d5', 'e4e5', 'f7f5', 'e5f6', 'g7f6',   # en passant
            'g1f3', 'b8c6', 'f1e2', 'c8e6', 'e1g1', 'd8d7',   # O-O
            'd2d4', 'e8c8'], timeout=60)                      # O-O-O

    def test_promotion(self):
        self.search([
            'h2h4', 'g7g5', 'h4g5', 'h7h6', 'g5h6', 'g8f6', 'h6h7', 'h8g8',
            'h7g8n', 'f6g8', 'a2a4', 'b7b5', 'a4b5', 'a7a6', 'b5a6', 'c8b7',
            'a6a7', 'b7c6', 'a7b8q'], timeout=60)

    def test_promotion_each_piece(self):
        """The GUI's promotion to each piece, where the move list holds
        other moves before the promotion's entries: Psion finds the entry
        with the piece (v4.2 picked another move: "Psion does not accept
        d7d8r", bestmove 0000, in a CCRL gauntlet game). Black takes the
        new piece."""
        e = self.engine
        fen = '8/3Pk3/5p1p/1nNpp1p1/1p4P1/1P3P2/1P3K1P/8 w - - 1 38'
        for piece in 'qrbn':
            e.send('position fen %s moves d7d8%s' % (fen, piece))
            e.send('go depth 3')
            line, before = e.expect('bestmove', 30)
            self.assertFalse([l for l in before if 'does not accept' in l],
                             before)
            self.assertEqual(line.split()[1], 'e7d8', (piece, line))

    def test_go_depth_nodes(self):
        """go depth and go nodes, alone and with movetime: the first limit
        reached ends the search."""
        e = self.engine
        moves = ['g2g4', 'a7a6', 'h2h4', 'h7h6']    # out of Psion's book
        def search(go):
            e.send('position startpos moves ' + ' '.join(moves))
            e.ready()
            start = time.time()
            e.send(go)
            line, before = e.expect('bestmove', 60)
            infos = [l.split() for l in before if analysis(l)]
            self.assertTrue(infos, before)
            self.assertTrue(Board(moves).plausible(line.split()[1]), line)
            return time.time() - start, infos[-1]
        # without a clock Psion's depths are even (2, 4, 6, ...): depth 6
        # until its iteration at depth 6 is complete (the next one may
        # have shown a line by then)
        used, info = search('go depth 6')
        self.assertIn(int(info[2]), (6, 8), info)
        self.assertLess(used, 5, info)
        # an odd depth: the next even one
        used, info = search('go depth 5')
        self.assertIn(int(info[2]), (6, 8), info)
        # depth 2 is done within a few ms: no 50 ms minimum to wait for,
        # which would take Psion into its iteration at depth 4
        used, info = search('go depth 2')
        self.assertEqual(int(info[2]), 2, info)
        # nodes: checked every 10 ms or so, so a little more
        used, info = search('go nodes 30000')
        nodes = int(info[info.index('nodes') + 1])
        self.assertGreaterEqual(nodes, 30000, info)
        self.assertLess(nodes, 60000, info)
        # with movetime, the time ends it
        used, info = search('go depth 15 nodes 100000000 movetime 500')
        self.assertLess(used, 1.5, info)

    def test_go_mate(self):
        """go mate: until a mate in at most that many moves is found, or
        another limit is reached."""
        e = self.engine
        # Legal's mate: 1. Bxf7+ Ke7 2. Nd5#
        legal = ['e2e4', 'e7e5', 'g1f3', 'd7d6', 'f1c4', 'c8g4', 'b1c3',
                 'g7g6', 'f3e5', 'g4d1']
        e.send('position startpos moves ' + ' '.join(legal))
        e.ready()
        e.send('go mate 2')
        line, before = e.expect('bestmove', 30)
        self.assertEqual(line.split()[:2], ['bestmove', 'c4f7'])
        self.assertIn('score mate 2 pv c4f7 e8e7 c3d5', ' '.join(before))
        # A mate in 3, from the score (2 units per ply), not the line.
        e.send('position fen 8/8/8/5k2/8/8/1K2R3/7Q w - - 0 1')
        e.ready()
        e.send('go mate 3')
        line, before = e.expect('bestmove', 30)
        self.assertIn('score mate 3', ' '.join(before))
        # Negative: being mated (here in 1 move).
        e.send('position fen 8/8/8/1Q6/4R3/8/k1K5/8 b - - 0 1')
        e.ready()
        start = time.time()
        e.send('go mate -1')
        line, before = e.expect('bestmove', 30)
        self.assertIn('score mate -1', ' '.join(before))
        self.assertLess(time.time() - start, 2.0)
        # No mate: the other limits end the search.
        moves = ['g2g4', 'a7a6', 'h2h4', 'h7h6']
        e.send('position startpos moves ' + ' '.join(moves))
        e.ready()
        start = time.time()
        e.send('go mate 3 movetime 800')
        line, before = e.expect('bestmove', 30)
        self.assertTrue(Board(moves).plausible(line.split()[1]), line)
        self.assertLess(time.time() - start, 2.0)
        self.assertNotIn('score mate', ' '.join(before))

    def test_takeback_promoted(self):
        """Psion takes back its move to reach the GUI's position, with a
        promoted Black piece on the board: such pieces have codes of their
        own until they move (D3 for a queen, 98 for a bishop, which is
        looked up on the search board), and a takeback restores them.
        v2.7 did not recognize the position the takeback led to, waited
        for two timeouts (5 s each) and set it up again: 16 s for a move
        after a ponder miss, found with python-chess."""
        e = self.engine
        # With the queen a8a7 is illegal (the a-file); with the bishop a
        # pawn more, so that the game is not drawn.
        for board, piece, king in (('K7/8/8/8/8/8/p7/7k', 'q',
                                    ['a8b8', 'a8b7']),
                                   ('K7/8/8/8/8/7p/p7/7k', 'b',
                                    ['a8a7', 'a8b7'])):
            fen = 'position fen %s b - - 0 1 moves a2a1%s' % (board, piece)
            self.takeback_promoted(e, fen, king)

    def takeback_promoted(self, e, fen, king):
        for before in ([], ['a8b7']):
            e.send('ucinewgame')
            e.send(' '.join([fen] + before))
            e.send('go movetime 300')
            move = bestmove(e, 15)
            self.assertNotEqual(move, '0000')
            # The GUI's game goes another way: Psion takes back its move
            # (and with before, the one before it as well).
            other = [m for m in king if m != move and m not in before][0]
            start = time.time()
            e.send(' '.join([fen, other]))
            e.ready()
            e.send('go movetime 300')
            line, lines = e.expect('bestmove', 30)
            used = time.time() - start
            self.assertNotEqual(line, 'bestmove 0000', lines)
            self.assertLess(used, 3.0, (before, move, other, lines))

    def test_game_over(self):
        """In a position Psion considers over (mate, stalemate) there is no
        move: bestmove 0000 at once, not after a search that never starts."""
        e = self.engine
        for position in ('position startpos moves f2f3 e7e5 g2g4 d8h4',
                         'position fen 7k/5Q2/6K1/8/8/8/8/8 b - - 0 1'):
            e.send('ucinewgame')
            e.send(position)
            e.ready()
            start = time.time()
            e.send('go wtime 60000 btime 60000')
            line, before = e.expect('bestmove', 10)
            self.assertEqual(line, 'bestmove 0000', position)
            self.assertLess(time.time() - start, 1.0, position)
            self.assertTrue(any(l.startswith('info string Game over')
                                for l in before), before)
        e.send('ucinewgame')
        self.search(['a2a3', 'h7h6', 'h2h3', 'a7a6'])

    def test_draw_claim(self):
        # Psion announces a draw (by its own repetition rule) when it plays
        # b2a1 here, flashing the kings; it then ignores '2' until a new
        # game is started. Found in a fastchess match.
        moves = (
        'g1f3 d7d5 c2c4 c7c6 b2b3 g8f6 c1b2 c8f5 g2g3 e7e6 f1g2 h7h6 e1g1 '
        'f8d6 f3d4 f5e4 d2d3 e4g2 g1g2 b8d7 b1d2 d8c7 c4d5 e6d5 d1c2 a8c8 '
        'd4f5 e8g8 a1c1 d6b4 d2f3 f8e8 e2e3 c6c5 a2a3 b4a5 b3b4 a5b6 b4c5 '
        'b6c5 d3d4 c5d6 c2b3 c7b8 b3b5 d7b6 f5d6 b8d6 c1c8 e8c8 f3e5 c8c2 '
        'f1c1 d6c7 c1c2 c7c2 b2a1 c2e4 g2g1 e4c2 g1g2 c2c1 a1b2 c1c2').split()
        self.search(moves, 'go wtime 35891 btime 34794 winc 1000 binc 1000',
                    timeout=120)
        self.engine.send('ucinewgame')
        self.search(['c2c4'], timeout=30)

    def test_self_play(self):
        moves = []
        self.engine.send('ucinewgame')
        for _ in range(12):
            moves.append(self.search(moves, 'go wtime 20000 btime 20000'))


class QuitTest(unittest.TestCase):

    def test_quit(self):
        e = Engine()
        e.send('uci')
        e.expect('uciok', 10)
        e.send('quit')
        self.assertEqual(e.proc.wait(10), 0)
        e.close()

    def run_options(self, *args):
        return subprocess.run(shlex.split(PSION) + list(args),
                              stdin=subprocess.DEVNULL, capture_output=True,
                              timeout=10)

    def test_version(self):
        for option in ('--version', '-v'):
            out = self.run_options(option)
            self.assertEqual(out.returncode, 0)
            self.assertRegex(out.stdout.decode(),
                             r'^Psion Chess engine in C \S+\r?\n$')

    def test_help(self):
        for option in ('--help', '-h'):
            out = self.run_options(option)
            self.assertEqual(out.returncode, 0)
            for name in ('--verbose', '--strict', '--version', '--help'):
                self.assertIn(name, out.stdout.decode())
            for name in ('--tm-options', '--clock-factor'):
                self.assertNotIn(name, out.stdout.decode())

    def test_invalid_option(self):
        for args in (('-x',), ('--cycles',), ('-c', '0'), ('--speed',),
                     ('-s', '0'), ('-s', '101'), ('--speed', '50%')):
            out = self.run_options(*args)
            self.assertEqual(out.returncode, 2)
            self.assertIn('psion: ', out.stderr.decode())

    def test_stateless(self):
        """By default a search depends only on its position: after other
        searches it gives the same lines as in a new process. No option
        Keep State is offered: it is --strict."""
        target = 'position startpos moves g2g4 a7a6 h2h4 h7h6'
        others = ['position fen r1b1k2r/ppppnppp/2n2q2/2b5/3NP3/2P1B3/'
                  'PP3PPP/RN1QKB1R w KQkq - 0 7',
                  'position fen 8/5pk1/6p1/3P4/1p3P2/1P4P1/5K2/8 b - - 0 40',
                  'position startpos']

        def lines(positions):
            e = Engine()
            try:
                e.send('uci')
                _, before = e.expect('uciok', 10)
                self.assertNotIn('Keep State', ' '.join(before))
                for pos in positions:
                    e.send(pos)
                    e.ready()
                    e.send('go depth 6')
                    _, out = e.expect('bestmove', 60)
                return [re.sub(r' (time|nps|hashfull) \d+', '', l)
                        for l in out if analysis(l)]
            finally:
                e.close()

        fresh = lines([target])
        self.assertTrue(fresh)
        self.assertEqual(lines(others + [target]), fresh)

    def test_many_moves(self):
        """A side with more than 76 moves (several queens): the user's
        list overflowed, and the engine stopped (docs/bugs.md, 4)."""
        # The end of the game that showed it, then positions where the
        # side to move, or the other side, has 84 to 119 moves.
        positions = [
            'position fen 8/6K1/2q5/5B2/1q6/6k1/8/5q2 b - - 0 79 '
            'moves f1f5 g7g8',
            'position fen 2q5/2QK3Q/8/8/6Q1/Q7/3k4/8 w - - 0 1 moves d7c8',
            'position fen 1Q5Q/q7/3Q4/Q1Q5/8/5k2/3Q4/7K w - - 0 1 '
            'moves h8g8',
            'position fen 1Q6/q3QK2/1qk4q/5B2/1R6/5q1q/8/1q6 b - - 0 1 '
            'moves a7b8',
            'position fen 1Q5Q/q7/3Q4/Q1Q5/8/5k2/3Q4/7K w - - 0 1',
            'position fen Q7/2QQQ1Q1/7Q/Q7/k7/8/8/K7 b - - 0 1',
            # The most moves possible (218).
            'position fen R6R/3Q4/1Q4Q1/4Q3/2Q4Q/Q4Q2/pp1Q4/kBNN1KB1 '
            'w - - 0 1',
            'position fen R6R/3Q4/1Q4Q1/4Q3/2Q4Q/Q4Q2/pp1Q4/kBNN1KB1 '
            'w - - 0 1 moves f1e1',
        ]
        for args in (), ('--strict',):
            for pos in positions:
                with self.subTest(args=args, position=pos):
                    e = Engine(args=('--verbose',) + args)
                    try:
                        e.send('uci')
                        e.expect('uciok', 10)
                        e.send(pos)
                        e.send('go movetime 200')
                        self.assertRegex(bestmove(e, 15),
                                         r'^([a-h][1-8]){2}[qrbn]?$|^0000$')
                        e.ready()
                    finally:
                        e.close()

    def test_go_without_position(self):
        """Before any "position", every "go" searches the start position."""
        e = Engine()
        try:
            e.send('uci')
            e.expect('uciok', 10)
            for _ in range(2):
                e.send('go movetime 300')
                move = bestmove(e, 15)
                self.assertTrue(Board().plausible(move), move)
        finally:
            e.close()

    def test_quiet(self):
        """Without --verbose nothing but UCI is written, until "debug on"."""
        e = Engine(args=(), stderr=subprocess.PIPE)
        e.send('uci')
        e.expect('uciok', 10)
        e.send('position startpos moves e2e4')
        e.send('go movetime 300')
        bestmove(e, 15)
        e.send('debug on')
        e.send('position startpos moves e2e4 e7e5')
        e.send('go movetime 300')
        bestmove(e, 15)
        e.send('quit')
        self.assertEqual(e.proc.wait(10), 0)
        err = e.proc.stderr.read().decode('utf-8', 'replace')
        e.proc.stderr.close()
        e.close()
        # Only the second search was reported: not the first move.
        self.assertNotIn('Ply 1,', err)
        self.assertIn('e2e4 e7e5', err)
        self.assertNotIn('DOSBox', err)

if __name__ == '__main__':
    PSION = sys.argv.pop(1)
    if os.path.exists(LOG):
        os.remove(LOG)
    unittest.main(verbosity=2)
