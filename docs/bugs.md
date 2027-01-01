# Bugs in Psion 2.13 and proposed fixes

Bugs found in Lang's engine, with their fixes. A fix that can change a
search is on by default and off with the command line option
`--strict`, with which the engine is Psion 2.13 as it was (psion-uci's behaviour,
`psion_game_set_strict()`). The crash handling of v4.1 (below) and the
longer lists of bugs 3 and 4 change no search that did not crash, and
the poll of bug 5 none at all; they are always on.

The rules for a fix, when one is made:
- it fixes a clear bug, not Psion's strength or style (no deeper search,
  no new evaluation terms);
- it is minimal: a few lines in `psion_engine/`, at the place of the bug;
- it is off with `--strict`, and then the program is Psion 2.13's
  (`make equiv` and `make validate` hold);
- it is listed here, in the release notes and in `--version` or the
  `id name` line;
- a calibration match shows what it changes (searches that never meet the
  bug should be the same make by make).

## 1. The repetition test ignores en passant and castling rights (fixed)

**Seen:** CCRL calibration gauntlet of v4.2.1, 2026-12-14, game 54
(Stash 14.0 against Psion). After 43. e4 Kd6 ... the position Kd6/Kc4
with Black to move came up for the second time by the rules, but for the
third time for Psion: the first time Black could take en passant
(f4xe3), so by the rules it was a different position. Psion declared a
draw (`info string Game over (Psion shows DRAW)`) and answered
`bestmove 0000`, which the GUI scored as an illegal move, a loss. The
score was 0.00, so about half a point was lost. All versions do this
(v4.0, v4.1, v4.2, v4.2.1 checked); psion-uci's `implementation.md`
documents it for castling rights.

**Effect:** a game ended early, scored as a loss by GUIs. Rare, but it
costs whole games.

**Proposed fix** (before the fix below): in the repetition test (around `41B5`, the check after
a move in the game loop), count a position as repeated only when the en
passant and castling rights are the same too. To be worked out from the
code: where the test keeps its positions, and whether the search's own
repetition test (`1E68`, the move back) needs the same.

**Alternative without an engine change:** the UCI program plays on when
Psion declares a draw that the rules do not (for example the first move
of Psion's last line, or a search with the draw test bypassed). Less
clean: the game then goes on with Psion's own record saying it is over.

**The fix** (2026-12-21), off with `--strict`: since the game is set
from scratch for each search, the end of the game no longer needs
Psion's record. The engine does not declare the draw unless strict
(`play()` in `psion_engine/game.c`), and the end of the game is decided
by the rules: at first by the adapter (`GameEnd()` in `adapter/chess.cpp`),
since phase 62 by the engine's `psion_game_status()`, which compares the
en passant and castling rights, and counts the 50 moves from the FEN's
halfmove clock.
The search's own repetition test (the move back) is unchanged: there a
repetition scored as a draw where the rights differ is a slip of the
evaluation, not a lost game. Test: `test_repetition_with_en_passant` in
`tests/uci_test.py`, the case of the game above set up from a FEN. The
makes of all searches are the same.

## 2. A king can move next to the other king (`1BD7`, `1E20`; fixed)

**Seen:** the Lichess bot (v4.0) stopped on 2026-12-13 with
`engine fault at 5BCE: unknown host address`: a king had been captured
deep in a search and Lang's code ran off the end of its piece list
(`docs/uci.md`, "A bug in Psion 2.13: a captured king"). v4.1 handles the
consequence: such a position is scored as lost for the side without a
king, and the move generator ends that side's list. Searches without a
king capture are unchanged.

**The cause:** make's test of a king move (`1E20`) asks whether a piece of
the other side attacks the target square (the walk at `1B69`). In that
walk the enemy king counts as an attacker only if the square is not
defended by the moving side (`1BD7`: the attack table at `5E00`/`5F80`).
That rule makes sense where the walk serves the exchanges (a king can
only take on an undefended square), but in the legality test it lets a
king step next to the other king onto a defended square. Kings do not
give check in Psion, so the other side may then take the king.

Which defenders count: make moves the king's own attacks to the
target's neighbours before the test, so the target must be defended by
another piece of the moving side (for example a pawn), as the test
below confirms.

**How such a move gets to make:** not through the move generator, which
leaves out king steps to squares in the opponent's attack table (`3320`),
where the enemy king's squares are too; and not through the recapture
(`136C`), which lets a king take only on a square the other side does
not defend. Most likely the killer (`13AC`): a king move kept from a
cutoff at the same ply in an earlier branch, where the enemy king stood
elsewhere. The killer is checked by `1A51` (`move_possible`: the piece
can make the move) and then by make, which has the hole.

**How rare:** a count on 2026-12-14 (150 king-and-pawn positions from
v4.0's calibration match, one second each, 575 million makes, about 355
million king moves through make's test) found no king move next to the
enemy king reaching that test. Replays of the bot's crashed session with
v4.2.1 (three, with the log's timing) did not meet it either; the crash
depended on the state Psion keeps between searches (killers) and on
timing. Nor did 20 whole games of that match, searched position by
position in one process as in a game (3,041 positions, half a second
each, about 2.7 billion nodes). So the killer path is not confirmed:
it is the only one found in the code, but the bug has been seen once,
in the bot's game.

**Proposed fix** (before the fix below): in make's king test (`psion_engine/makemove.c`, after the walk
at `1E20`), also take the move back when the target square is next to
the other king:

```c
/* Fix: a king may not move next to the other king (1BD7 lets it when
 * the square is defended). */
uint8_t t = (uint8_t)(move & 0xEE);
uint8_t k = (uint8_t)PIECES(!black)->at[15];    /* the other king */
int df = ((t >> 1) & 7) - ((k >> 1) & 7), dr = (t >> 5) - (k >> 5);
if (df >= -1 && df <= 1 && dr >= -1 && dr <= 1)
    return take_back(entry, l);
```

(The squares are the low bytes of the word board at `5B00`: the file in
bits 1..3, the rank in bits 5..7.) Generated moves and recaptures never
reach the new test with such a target, so searches without the bug stay
the same make by make; only such a killer is refused, as a generated
move would be. With the fix, v4.1's handling of a captured king stays as
a safety net.

**Priority:** low; since v4.1 it costs at most a few nodes on rare
occasions.

**The fix** (2026-12-21), as proposed, in `king_attacked()`
(`psion_engine/makemove.c`); off with `--strict`. As no search was found to
meet the bug, `tests/unit/test_engine.c` (in `make check`) sets the
case up by hand: White Kd4, Pc4, Black Ke6, the list's entry of Kd4-c5
made as Kd4-d5, as a killer would be. Strict, make takes the move (the
bug: d5 is defended by the pawn, so the walk does not count the black
king); with the fix it is taken back. The defender is indeed another
piece: to the undefended e5 the king is refused either way. Searches
are otherwise the same make by make (`make equiv`, random searches).

## 3. Nothing bounds the move lists (fixed in the port)

**Seen:** in the code, while planning phase 8's move lists (2026-12-16);
not in a game.

**The cause:** the search's move lists grow down from `9074`, one ply's
list below the other's, in a buffer that ends at `7B00`; below it is the
history (`7272..7AFF`). Nothing in Lang's code checks the lists' end:
in a deep enough search they run past the kept list (`7C78..7E77`) and
the user's list (`7C32` down), which is harmless (neither is read before
it is written again: the kept list is read only at a search's start and
written after Psion's move; the user's list is made and used at the
user's turn), and then into the history, which is not: the game's moves,
which the repetition test and the take-back read, are overwritten. The
port faults there instead (`engine fault: not an address of the move
lists`), which ends the game.

**How likely:** 1,373 entries fit between `9074` and `7B00`. A search of
30 seconds (a tactical middle game, depth 15) used 541. The plies are
limited (about 20, by the per-ply routines), but 50 to 100 moves a ply
would exceed the space; in practice the deep plies have few moves, so it
takes a very long search in a wide position (infinite analysis).

**Proposed fix** (before the fix below): a search buffer larger than Lang's (the lists need no
other change), or, keeping his size, a clean end before the buffer's end
(the generator refusing a list that would not fit, as a cutoff). The
first is simpler and changes no search that fits in Lang's buffer.

**The fix** (2026-12-21): the first. The search's lists have a buffer
with room for 3,422 entries (handles from `5B00` up, where Lang's stop
at `7B00`; `LISTS_START`, `psion_engine/vars_searcher.h`), 180 a ply for the
19 plies of the deepest search, which deep plies with their captures
and checks never come near. No search that fits in Lang's buffer
changes (`make equiv` and 280 random searches at depth 5 the same make
by make), so there is no switch for it, as for bug 4. Beyond the
buffer the port still faults. With `--strict`, a search whose lists pass
Lang's buffer gives a notice (`struct psion_host`'s `notice`, once per
search), since Psion 2.13 would have overwritten the game's moves there.

## 4. The user's move list has room for 76 entries (fixed in the port)

**Seen:** the match of v4.3-12-gdec0db6, 2026-12-20, game 378 (micro-Max
against Psion): with three queens and mate in one Psion stopped with
`engine fault at 90FE: not an address of the move lists`, a loss. v4.3
does the same.

**The cause:** the list of the user's legal moves grows down from `7C32`,
and `7B00` is 76 entries below. In Lang's memory a longer list (a side
with several queens) runs into the far end of the history (`7AFF` down),
which only a game of many hundreds of plies uses, so it is harmless
there. The port gave the list a buffer of its own of the same size, and
faulted where it ended. The list is made for each move of the UCI
`position` command and, with `--strict`, at each turn of the user.

**The fix:** a buffer with room for 972 entries (`USER_LISTS`,
`psion_engine/vars_searcher.h`); 16 pieces have at most 432 moves. No search
changes, so there is no switch for it. With `--strict`, a user's list of
more than 76 entries gives a notice (once per search or set-up). Test: `test_many_moves` in
`tests/uci_test.py`.

## 5. A search that goes no deeper than the root never reads the keyboard (fixed in the port)

**Seen:** in psion-uci, in a locked pawn ending where every move of
Black's king repeats a position: at level Infinite Psion did not move,
and MOVE-NOW (the key `M`) did not stop it. psion-uci then also set
level 11, which ends the search at step 1Bh.

**The cause:** Psion reads its keyboard only below the root, where it
generates a ply's moves (`generate_moves()` in `psion_engine/search.c`).
A root move that repeats a position is scored as a draw at once, without
a search below it. When every root move does, each iteration makes the
root moves, takes them back and ends without reading the keyboard; at
level Infinite the iterations never end, so nothing can stop the search.
At the other levels the search stops at step 1Bh.

**The fix:** by default the search ends after such an iteration, since
the next would only repeat it: the search is complete
(`PSION_END_COMPLETE` in `psion_game_think()`'s result,
[api.md](api.md)). With `--strict`, where Psion iterates on, the engine polls the host once at the end of an
iteration that has not polled (`choose_move()`), so a host can stop
every search from its `poll` callback, and gives a notice (once per
search): Psion 2.13 would hang there at level Infinite. Other iterations poll many times,
so in neither mode does a search change (`make equiv`, `make validate`).
The UCI program also checks every 1,024 makes, as before. Tests: `test_no_poll` in
`tests/unit/test_engine.c` (a host that stops only from `poll`), and
`test_locked_pawn_ending` and `test_repetition_after_reply` in
`tests/uci_test.py`.

## 6. The fifty-move count is not the rule's (harmless; fixed by default in `psion_game_status()`)

**Seen:** in reading the code, with phase 60 (`docs/porting/plan.md`).

**The cause:** Psion counts the plies since its last irreversible move
(`next_ply()` in `psion_engine/helpers.c`, read only by the game's draw
test, `repeated_twice()` in `repeat.c`). Two things differ from the rule:
the count starts again after castling, which the rule does not do, and
it starts at 0 at a set-up, so a FEN's halfmove clock is lost.

**Effect:** none on a game's result. Both can only make Psion declare
the draw later than the rule allows, never earlier, and no search reads
the count.

**The fix:** in play, since bug 1's fix, the fifty moves are decided by
the rule, from the FEN's halfmove clock: at first by the adapter, since
phase 62 by the engine's `psion_game_status()`, which has done it since
phase 60 in the default mode: a halfmove clock reset
only by a capture or a pawn move, from `struct psion_setup`'s
`halfmoves`, and a mate stands on the hundredth half-move. With
`--strict` it is Psion's count. Test: `test_rules_draw` in
`tests/unit/test_engine.c`.

## 7. No draw by insufficient material (fixed by default)

**Seen:** Psion never declares a draw when neither side can mate, for
example king against king and knight.

**Effect:** none on Psion's play: such a position has legal moves, the
search runs as usual and its scores come out near a draw. Only the end
of the game goes unseen.

**The fix:** by default the UCI program declares it (phase 22), with the
engine's `psion_game_status()` since phase 62 (before, by its own rules
in `adapter/chess.cpp`). Since phase 61 that call reports it: kings only, or with a single knight or bishop, or
with bishops only, all on squares of one colour (of either side). Neither
search changes. With `--strict` it is Psion's: no such draw. Test:
`test_material_draw` in `tests/unit/test_engine.c`.

## 8. After its own draw Psion refuses to search (fixed by default)

**Seen:** in the game of bug 1. Psion's test found a third repetition
that the rules did not, and Psion then played no move at all: the UCI
program answered `bestmove 0000`, which the GUI scored as an illegal
move, a loss. The false draw is bug 1; that Psion would not play on is
a separate one.

**The cause:** Psion's game loop ends the game at its draw (`240B` the
test, `2498` the game over): it shows DRAW and waits for a key, and does
not search again. The port kept that: `psion_game_think()` gives no
move (`PSION_END_GAME_OVER`) when Psion's draw has ended the game, and `psion_game_play()`
refuses a move after it.

**Effect:** whenever Psion's draw and the GUI's view of the game
differ, Psion has no move to give. With bug 1 that cost a game. Even
with an exact draw test it is a hazard: under UCI the game goes on until
the GUI ends it, and a repetition or the fifty moves end a game only
when a player claims the draw, so a GUI may well ask for a move in a
drawn position.

**The fix** (with bug 1's, 2026-12-21), off with `--strict`: by default
the engine does not end the game at its draw, and `psion_game_think()` searches a drawn position like any other.
The search is sound there: its own repetition test scores the moves
that repeat a position again as draws, and the others are searched as
usual (a threefold repetition of the start position, searched to step 9,
gives the same move and score as the start position). With `--strict`
Psion stops as it did.

**The UCI program** (phase 64), off with `--strict`: at a draw by the
rules (`psion_game_status()`, [api.md](api.md)) it says so, with `info
string Draw by the rules (threefold repetition)`, `(fifty-move rule)` or
`(insufficient material)`, and then searches and plays a move, so that
a GUI that leaves the draw to a claim gets one. `bestmove 0000` only
after a mate or a stalemate, where there is no move. With `--strict` it
answers `bestmove 0000` at Psion's draw, as psion-uci. Tests:
`test_draw_during_entry`, `test_fifty_move_rule_after_fen`,
`test_insufficient_material` and `test_repetition_with_en_passant` in
`tests/uci_test.py`.

