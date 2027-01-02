"""xboard integration tests: drive the real program through CECP v2.

usage: python3 -I xboard_test.py ENGINE_COMMAND

ENGINE_COMMAND is the program, optionally with a wrapper, e.g.
"wine ../psion.exe". The program speaks xboard until it gets "uci".
"""
import queue
import re
import shlex
import subprocess
import sys
import threading
import time
import unittest

PSION = None

# The thinking output: ply score time nodes pv.
THINKING = re.compile(r'^(\d+) (-?\d+) (\d+) (\d+) ([a-h][1-8][a-h][1-8][qrbn]?'
                      r'( [a-h][1-8][a-h][1-8][qrbn]?)*)$')
MOVE = re.compile(r'^move [a-h][1-8][a-h][1-8][qrbn]?$')
MIDGAME = 'r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N2N2/PP2BPPP/R2QKB1R w KQ - 0 9'


class Engine:
    def __init__(self):
        self.proc = subprocess.Popen(shlex.split(PSION), stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL, bufsize=0)
        self.lines = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for raw in self.proc.stdout:
            line = raw.decode('utf-8', 'replace')
            if line.endswith('\r\n'):
                line = 'LINE ENDS IN CR: ' + line
            self.lines.put(line.strip())

    def send(self, line):
        self.proc.stdin.write((line + '\n').encode())
        self.proc.stdin.flush()

    def expect(self, prefix, timeout):
        """The first line starting with prefix, and the lines before it."""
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
        """The lines output during duration seconds."""
        seen = []
        end = time.time() + duration
        while time.time() < end:
            try:
                seen.append(self.lines.get(timeout=end - time.time()))
            except queue.Empty:
                pass
        return seen

    def sync(self, n=1, timeout=30):
        """Everything before a ping answered; the lines before the pong."""
        self.send('ping %d' % n)
        return self.expect('pong %d' % n, timeout)[1]

    def close(self):
        if self.proc.poll() is None:
            self.send('quit')
            try:
                self.proc.wait(10)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        self.proc.stdin.close()
        self.proc.stdout.close()


class XboardTest(unittest.TestCase):
    def setUp(self):
        self.e = Engine()
        self.e.send('xboard')
        self.e.send('protover 2')
        _, seen = self.e.expect('feature done=1', 10)
        self.features = ' '.join(seen)
        self.e.send('new')

    def tearDown(self):
        self.e.close()

    def test_features(self):
        for f in ('setboard=1', 'usermove=1', 'ping=1', 'analyze=1',
                  'time=1', 'san=0', 'option="OwnBook -check 1"',
                  'option="Move Overhead -spin 10 0 5000"',
                  'option="Clock Buffer -spin 100 0 5000"'):
            self.assertIn(f, self.features)
        self.assertEqual(self.e.sync(), [])

    def test_options(self):
        for o in ('OwnBook=0', 'MoveOverhead=20', 'ClockBuffer=0',
                  'Move Overhead=20', 'Clock Buffer=0'):
            self.e.send('option ' + o)
        self.assertEqual(self.e.sync(), [])
        for o in ('OwnBook=2', 'Move Overhead=-1', 'Clock Buffer=x',
                  'Hash=16', 'OwnBook'):
            self.e.send('option ' + o)
            self.assertEqual(self.e.sync(), ['Error (bad option): ' + o])

    def test_own_book_off(self):
        self.e.send('option OwnBook=0')
        self.e.send('post')
        self.e.send('st 1')
        self.e.send('usermove e2e4')
        _, seen = self.e.expect('move ', 10)
        self.assertTrue([s for s in seen if THINKING.match(s)], seen)

    def test_move_overhead(self):
        self.e.send('option Move Overhead=600')
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('st 1')
        start = time.time()
        self.e.send('go')
        self.e.expect('move ', 10)
        self.assertLess(time.time() - start, 0.8)

    def test_book_reply(self):
        self.e.send('usermove e2e4')
        line, _ = self.e.expect('move ', 10)
        self.assertRegex(line, MOVE)

    def test_plays_white_after_go(self):
        self.e.send('go')
        line, _ = self.e.expect('move ', 10)
        self.assertRegex(line, MOVE)

    def test_thinking_output_and_st(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('post')
        self.e.send('st 1')
        start = time.time()
        self.e.send('go')
        line, seen = self.e.expect('move ', 10)
        self.assertLess(time.time() - start, 3)
        thinking = [s for s in seen if THINKING.match(s)]
        self.assertTrue(thinking, seen)
        depths = [int(s.split()[0]) for s in thinking]
        self.assertEqual(depths, sorted(depths))
        # The move is the first of the last line.
        self.assertEqual(line.split()[1], thinking[-1].split()[4])

    def test_st_0_with_time(self):
        # cutechess's st=0.5: "st 0", and the time for the move as the clock.
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('st 0')
        self.e.send('time 80')
        start = time.time()
        self.e.send('go')
        self.e.expect('move ', 10)
        self.assertGreater(time.time() - start, 0.5)
        self.assertLess(time.time() - start, 1.5)

    def test_nopost(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('nopost')
        self.e.send('st 0.5')
        self.e.send('go')
        _, seen = self.e.expect('move ', 10)
        self.assertFalse([s for s in seen if THINKING.match(s)], seen)

    def test_sd(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('sd 3')
        self.e.send('go')
        _, seen = self.e.expect('move ', 30)
        depths = [int(s.split()[0]) for s in seen if THINKING.match(s)]
        self.assertTrue(depths)
        self.assertLessEqual(max(depths), 4)

    def test_move_now(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('level 0 60 0')
        self.e.send('time 360000')
        self.e.send('otim 360000')
        self.e.send('go')
        time.sleep(1)
        start = time.time()
        self.e.send('?')
        self.e.expect('move ', 5)
        self.assertLess(time.time() - start, 1)

    def test_clock(self):
        # A time control: the moves come within the clock.
        self.e.send('level 40 0:10 0')
        self.e.send('time 1000')
        self.e.send('otim 1000')
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        start = time.time()
        self.e.send('go')
        self.e.expect('move ', 10)
        self.assertLess(time.time() - start, 2)

    def test_mate_claim(self):
        self.e.send('force')
        self.e.send('setboard 7k/8/6K1/8/8/8/8/R7 w - - 0 1')
        self.e.send('st 1')
        self.e.send('go')
        line, _ = self.e.expect('move ', 10)
        self.assertEqual(line, 'move a1a8')
        self.e.expect('1-0 {White mates}', 5)

    def test_user_mates(self):
        self.e.send('force')
        self.e.send('setboard 7k/8/6K1/8/8/8/8/R7 w - - 0 1')
        self.e.send('playother')
        self.e.send('usermove a1a8')
        self.e.expect('1-0 {White mates}', 5)
        self.assertFalse([s for s in self.e.sync() if s.startswith('move')])

    def test_stalemate_claim(self):
        self.e.send('force')
        self.e.send('setboard 7k/5K2/8/8/8/8/8/6Q1 w - - 0 1')
        self.e.send('playother')
        self.e.send('usermove g1g6')
        self.e.expect('1/2-1/2 {Stalemate}', 5)

    def test_illegal_move(self):
        self.e.send('usermove e2e5')
        self.assertEqual(self.e.sync(), ['Illegal move: e2e5'])

    def test_illegal_position(self):
        self.e.send('force')
        self.e.send('setboard 8/8/8/8/8/8/8/8 w - - 0 1')
        seen = self.e.sync()
        self.assertIn('tellusererror Illegal position', seen)
        # The game is as it was.
        self.e.send('usermove e2e4')
        self.assertEqual(self.e.sync(2), [])

    def test_undo_remove(self):
        self.e.send('force')
        for m in ('e2e4', 'e7e5', 'g1f3'):
            self.e.send('usermove ' + m)
        self.e.send('remove')
        self.e.send('usermove e7e5')
        self.e.send('undo')
        self.e.send('undo')
        self.e.send('usermove e2e4')
        self.e.send('undo')
        self.e.send('undo')
        self.assertEqual(self.e.sync(), ['Error (no moves to take back): undo'])

    def test_analyze(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('post')
        self.e.send('analyze')
        seen = self.e.silent(1.5)
        thinking = [s for s in seen if THINKING.match(s)]
        self.assertTrue(thinking, seen)
        self.assertFalse([s for s in seen if s.startswith('move')])
        self.e.send('.')
        self.e.expect('stat01: ', 5)
        self.e.sync(4, 2)       # answered during the analysis
        # A move: the analysis goes on from the new position.
        # (Analysis searches without the book, whatever OwnBook says.)
        self.e.send('usermove c4d5')
        seen = self.e.silent(1.5)
        thinking = [s for s in seen if THINKING.match(s)]
        self.assertTrue(thinking, seen)
        self.assertNotEqual(thinking[-1].split()[4], 'c4d5')
        self.e.send('undo')
        self.e.send('exit')
        self.assertEqual([s for s in self.e.sync() if not THINKING.match(s)], [])
        self.assertEqual(self.e.silent(0.5), [])

    def test_ping_while_thinking(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('nopost')
        self.e.send('st 1')
        self.e.send('go')
        self.e.send('ping 7')
        _, seen = self.e.expect('pong 7', 10)
        self.assertTrue([s for s in seen if s.startswith('move ')], seen)

    def test_force_while_thinking(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('st 5')
        self.e.send('go')
        time.sleep(0.5)
        self.e.send('force')
        seen = self.e.sync(3, 3)
        self.assertFalse([s for s in seen if s.startswith('move')], seen)

    def test_book(self):
        self.e.send('bk')
        self.e.expect('e2e4', 5)
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('bk')
        self.e.expect('no book moves', 5)

    def test_hint(self):
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('st 0.5')
        self.e.send('go')
        self.e.expect('move ', 10)
        self.e.send('hint')
        self.e.expect('Hint: ', 5)

    def start_pondering(self):
        """Psion (White, st 1) moves and ponders; its expected reply."""
        self.e.send('force')
        self.e.send('setboard ' + MIDGAME)
        self.e.send('post')
        self.e.send('hard')
        self.e.send('st 1')
        self.e.send('go')
        self.e.expect('move ', 10)
        self.e.send('hint')
        return self.e.expect('Hint: ', 5)[0].split()[1]

    def test_ponder_hit(self):
        expected = self.start_pondering()
        seen = self.e.silent(1.5)
        # It searches while waiting, and sends no move.
        self.assertTrue([s for s in seen if THINKING.match(s)], seen)
        self.assertFalse([s for s in seen if s.startswith('move')], seen)
        start = time.time()
        self.e.send('usermove ' + expected)
        line, _ = self.e.expect('move ', 10)
        self.assertRegex(line, MOVE)
        self.assertLess(time.time() - start, 1.5)

    def test_ponder_miss(self):
        expected = self.start_pondering()
        time.sleep(0.5)
        other = 'h7h6' if expected != 'h7h6' else 'a7a6'
        self.e.send('usermove ' + other)
        line, seen = self.e.expect('move ', 10)
        self.assertRegex(line, MOVE)
        self.assertNotIn('Illegal move: ' + other, seen)
        # The game is the one played: the expected move was taken back.
        self.e.send('force')
        self.e.send('undo')
        self.e.send('undo')
        self.e.send('usermove ' + other)
        self.assertEqual([s for s in self.e.sync() if not THINKING.match(s)], [])

    def test_ping_and_easy_while_pondering(self):
        self.start_pondering()
        time.sleep(0.3)
        start = time.time()
        self.e.sync(5, 2)       # answered at once
        self.assertLess(time.time() - start, 1)
        self.e.send('easy')
        self.e.sync(6, 2)
        self.assertEqual(self.e.silent(1), [])

    def test_force_while_pondering(self):
        expected = self.start_pondering()
        time.sleep(0.3)
        self.e.send('force')
        self.e.send('usermove ' + expected)
        seen = self.e.sync(7, 3)
        self.assertFalse([s for s in seen if s.startswith('move')], seen)
        self.assertEqual(self.e.silent(1), [])

    def test_ponder_on_book_move(self):
        # In the book the ponder search ends at once; its move is held.
        self.e.send('hard')
        self.e.send('usermove e2e4')
        self.e.expect('move ', 10)
        self.e.send('hint')
        expected = self.e.expect('Hint: ', 5)[0].split()[1]
        time.sleep(0.5)
        start = time.time()
        self.e.send('usermove ' + expected)
        self.e.expect('move ', 5)
        self.assertLess(time.time() - start, 0.5)

    def test_unknown_command(self):
        self.e.send('frobnicate')
        self.assertEqual(self.e.sync(), ['Error (unknown command): frobnicate'])


class UciHandOverTest(unittest.TestCase):
    def test_uci_first(self):
        e = Engine()
        try:
            e.send('uci')
            e.expect('uciok', 10)
            e.send('isready')
            e.expect('readyok', 10)
        finally:
            e.close()

    def test_uci_after_xboard(self):
        e = Engine()
        try:
            e.send('xboard')
            e.send('protover 2')
            e.expect('feature done=1', 10)
            e.send('uci')
            e.expect('uciok', 10)
            e.send('position startpos moves e2e4')
            e.send('go depth 3')
            e.expect('bestmove ', 10)
        finally:
            e.close()


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    PSION = sys.argv.pop(1)
    unittest.main()
