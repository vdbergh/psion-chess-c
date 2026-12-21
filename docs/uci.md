# The UCI front end

`./psion` is Psion Chess 2.13 as a UCI engine, like psion-uci, but with
the engine running in C (`engine/`) instead of under DOSBox. It aims at
psion-uci's behaviour: the same UCI commands, options, `info` lines,
time management and handling of positions. It leaves out psion-uci's
options for the emulated PC (`Cycles`, `Speed`, `UCI_LimitStrength`,
`UCI_Elo`, `--cycles`, `--speed`, `--elo-options`), and `-d`: it needs
none of Psion's files.

## Psion's data

Psion's start-up leaves the engine's memory filled from two files:
`Chess2.ovl`'s data segment, and a block of `Chess7.ovl` at `4038`.
`tools/gendata.py` copies what the port needs into two generated files.
Which data is the engine's was found with a build of the program that
records the engine's reads of bytes that still have their value from
the file. That build ran psion-uci's integration tests, the seven test
positions to depth 6 and a 160-ply game with a clock, and read:

| Data | Bytes (non-zero) | Read by the engine |
|---|---|---|
| `0360`..`263F`: the per-ply and piece tables, the key table, the evaluation tables, the book | 8,928 | 99% |
| the rest of `Chess2.ovl`'s data segment (Psion's runtime data, file names, texts, buffers) | 3,142 | 1 byte (at `5A40`) |
| the block of `Chess7.ovl` (texts, key letters) | 1,942 | 10 bytes (the key letters) |

The first goes to `engine/data.c` (Lang's), the others to
`adapter/psion_data.c` (Psion's). Together they give the very memory
Psion's files gave, byte for byte.

## How it works

psion-uci drives Psion with key presses, reads the game from Psion's
memory and the rest from its screen, while DOSBox runs Psion in real
time. The port keeps the keys but replaces the rest:

- **The engine** includes Lang's game loop (`engine/game.c`, rewritten
  by hand from the lifted code: see [harness.md](porting/harness.md#the-game-loop)).
  It runs only while the adapter calls it. Where Psion would wait for a
  key (its input loop, set-up mode, the end of a game, the promotion
  prompt), the loop returns to the adapter. A search is a call
  (`psion_game_think()`, since phase 10): what `C` and the loop do up
  to the search (`244A`), and the search, which returns the move
  without playing it (`244D` is not run); the next search sets the game
  from scratch anyway.
- **The keys** that remain are the ones psion-uci presses, given as calls at the
  places where Psion waits for them (`psion_game_...()` in
  `engine/psion_engine.h`): `$`, `2`, `C`, `E`, `L`, `T`, F3, and in
  set-up mode `E`, `C`, `0` and the piece letters. A key goes through
  Lang's own handling (its key table, the keys that act at once). The
  cursor keys only move the cursor, which Psion's code keeps in the byte
  `0352` (0 = a8 .. 63 = h1): `psion_game_enter()` and
  `psion_game_setup_put()` take the square.
- **The game** is set from scratch for each new position and before
  each search (since phase 10 of the [plan](porting/plan.md)), by
  `psion_game_set_position()` (`engine/game.c`), directly: a new game,
  a FEN through set-up's routines (`267A`: the piece lists, the checks),
  then each move found among the legal ones and made and recorded as a
  typed move is (`2606`). A draw by repetition or the 50 moves ends the
  game there, as in Psion. With `Keep State` the adapter calls
  `psion_game_replay_position()` instead, which goes through the game
  loop as the keys of psion-uci would (a new game (`$`), two-player mode
  (`2`), set-up mode, the moves typed): the loop scores the user's moves
  after each move and counts the random number up, as in psion-uci. Both
  leave the same position, history and piece slots: with `Keep State`
  off, the searches are the same either way.
  - A FEN is put on the game's board as set-up mode puts it: from a new
    game, the squares that keep the start position's piece keep its
    code, and so a king or rook its castling rights; the others get a
    piece's code as its letter gives it (`2621`). The adapter chooses
    the squares as `SetupKeys()` in `chess.cpp` types them for
    psion-uci (`setup_squares()`). Then `267A`, F3's end of set-up mode,
    builds the pieces' lists from the board, so the piece indices are
    those of psion-uci (see "Piece indices after a FEN" in psion-uci's
    `search-internals.md`).
  - Each move is looked up in the user's list as Enter on its squares
    finds it (`0599`; a promotion's piece as the prompt takes it,
    `075C`) and played as a move typed (`2606`).

  psion-uci instead brings Psion's game to the GUI's by takebacks, new
  games and moves, each with F3 F3 first. Since Psion's takeback plays
  the game again from its start (`278D`), the pieces have the same
  slots either way, and the searches the same makes (`make validate`).
  The adapter follows the game through the engine's recording of each
  move (`0C26`), not through the board, and after setting up a
  position checks Psion's search board against the game. The other
  keys (`E`, `L`) still go through the game loop, and so do the moves
  of the interactive mode (F3 F3, Enter, Enter, `C`, the search and
  Psion's move played, as psion-uci).
- **The screen** is not drawn, and the engine keeps none of its state
  but the cursor (the text line and the like are gone). Psion's
  messages come from its message stub (`35C0`, message number in AL):
  YOUR MOVE, THINKING, CHECKMATE, STALEMATE, DRAW, SET-UP POSITION
  WHITE/BLACK, PROMOTE TO, ILLEGAL MOVE, and so on; the interactive
  mode shows them. The texts are taken from `Chess7.ovl`. Whether the
  game is over the adapter asks the engine (`psion_game_end()`). Two-player
  mode, the level and easy mode come from the engine
  (`psion_game_level()` and the like in `engine/psion_engine.h`).
- **The analysis** comes from psion-uci's `nodes.cpp`, which there sits
  in a DOSBox page handler that sees Psion's writes. Here the engine
  reports the same writes, with their values, where Lang's code makes
  them (`struct psion_analysis`, `engine/analysis.c`):
  - the PV Psion copies for its display;
  - the iteration counter;
  - the root window (fail lows and highs);
  - the ply counter (seldepth), with the move made last;
  - Psion's time targets and the time of the search, which the adapter
    replaces or caps.

  The node count, as in psion-uci, is the writes of 0 to the search
  board, two per node; the engine counts them
  (`psion_board_zero_writes()`). Until 2026-12-14 the adapter watched
  the writes itself (the machine model's write watch over
  `5A67`..`7161`), and depended on where they were kept.
- **During a search** the adapter takes over at every keyboard poll of
  the search (and every 1,024 makes, for a search that does not poll).
  There it does what psion-uci does at every tick:
  - it reads the input (`stop`, `ponderhit`, `isready`, `quit`; other
    commands wait until the search has ended);
  - it runs Psion's clock;
  - it sends the `info` lines;
  - it decides on MOVE-NOW, which it gives at that poll with
    `psion_game_move_now()` (what the key `M` did there, `0662`: no
    longer two-player mode, and time up), with level 11 as psion-uci
    does.
- **Psion's clock**: once per Psion's second (1.044 s divided by the
  clock factor, 300 by default as in psion-uci), the adapter calls the
  clock routine `0B7B`, as the timer interrupt would.
- **The rest** is psion-uci's logic, which `adapter/uci.cpp` follows
  closely:
  - the time management: Psion's own with a clock. psion-uci's older
    time management, in which the adapter
    decided when Psion moved (`--alt-tm`), was retired on 2026-12-14,
    with the options that only tuned it: of `--tm-options` there remain
    those of the time Psion is given for a move (`TM Moves`, `TM Moves
    Sudden Death`, `TM Moves Slope`, `TM Moves Min`, `TM Increment`,
    `TM Scale`, `TM Target`, `TM Max Share`). MOVE-NOW still ends the
    searches without a clock (`movetime`, `depth`, `nodes`, `mate`) and
    a `stop`;
  - pondering;
  - the handling of positions Psion refuses (after a game has ended,
    or a set-up it does not take);
  - book moves and game ends;
  - the commands deferred during a search.

  `adapter/chess.cpp` is psion-uci's own file, copied unchanged.

Differences from psion-uci that a GUI can see:

- **Speed.** It is about 6 to 10 times as fast: 0.6 to 1.6M nodes per
  second on the test machine, against 130 to 150K.
- **Node counts in `info` lines.** psion-uci counts the nodes when it
  sends a line, once per emulated millisecond. The port sends a line at
  the first poll after Psion copied it, so its counts are closer to the
  moment the line was found.
- **No `--alt-tm`**, and of the `TM` options only those of the time
  Psion is given for a move (see above).
- **Each search on its own** (phase 9 of the
  [plan](porting/plan.md)). In psion-uci, as in Lang's code, the
  killers and the random number go on from search to search, so a
  search depends on the ones before it in the process, through new
  games too ([engine.md](engine.md#what-a-search-inherits)). The port
  by default starts each search with the killers of the start-up image
  (all empty) and a random number taken from the position (the board
  and the side to move), so that the same `position` and `go` give the
  same search whatever came before. A search's node count is then half
  its own writes of 0000 to the search board, not the difference of
  the halved totals, which could be one more or less. The option
  `Keep State` (a check, off by default) gives psion-uci's behaviour.
- **Book moves** depend on the time Psion waited for the last key (the
  counter `714E`). By default the port takes the random number from
  the position instead, so the book's choice is the same each time in
  a position. With `Keep State` the port adds the time the adapter
  waited to it, so its book choices are random too, though not the
  same as psion-uci's. With `Keep State`, the random number also
  counts the passes of the input loop, which are not psion-uci's since
  the game is set from scratch without keys; so are the writes of 0000
  behind the node count, which can then differ from psion-uci's by
  one.

## A bug in Psion 2.13: a captured king

Psion lets a king move next to the other king when the square is
defended: in its attack test (`1BD7`) the enemy king does not count as
an attacker of a square that is defended, and the moving king itself
defends the squares around it. Kings do not give check in Psion, so the
other side may then make any move, and the king can be taken. The
move generator does not produce such moves: it leaves out every king
step to a square in the opponent's attack table (`3320`), which holds
the enemy king's squares too. Only a king move that make gets from
elsewhere can reach the hole in its test, probably a killer or the
move tried before in a sibling position (not traced). In a count on
2026-12-14 (150 king-and-pawn positions from a calibration match, one
second each, 575 million makes) not one king move next to the other
king reached make's test. So this happens only deep in the search, and
very rarely: it was found when the
Lichess bot (v4.0) stopped with `engine fault at 5BCE: unknown host
address` (2026-12-13), and it did not come up in the calibration match.

When a king has been captured, Lang's code walks past the end of the
side's piece list into the next table and jumps to whatever is there
(in DOSBox, data run as code). The port does this instead:
- the evaluation (`engine/evaluate.c`) scores the position as lost for
  the side whose king is gone;
- the move generator (`engine/movegen.c`) ends that side's list without
  king moves;
- the engine reports it (`psion_notice()`), and the UCI program sends
  `info string Psion: a king was captured in the search ...` once per
  search.

Nothing else changes: searches that do not capture a king are the same,
make by make (`make validate`, `make handdiff`).

The cause, how such a move reaches make (most likely the killer) and a
proposed fix are in [bugs.md](bugs.md).

## Validation

`make ref` builds the reference: psion-uci, at the commit the patch was
made for, with `validation/reference.patch`. `make validate`
(`tests/validate.sh`) then runs:

1. **The unit tests** of the adapter's chess logic (`make check`,
   psion-uci's `test_chess.cpp`).
2. **The program:** one UCI session is sent to both
   (`tests/validate_uci.py`), with `Keep State` on in the port (as in
   steps 3 and `make equiv`).
   - The session has 14 positions: from the start and from FENs, with
     a promotion, an underpromotion, mates and book moves. They come in
     an order that makes psion-uci take moves back and start new games
     between the searches (the port sets each from scratch).
   - Both search with `go infinite` and `PSION_VALIDATE_DEPTH=5`, which
     stops a search in both at the same keyboard poll: the first one
     after an iteration of depth 5 has completed. The patch gives
     psion-uci the key there itself.
   - Every search must have the same makes, in the same order, with
     MOVE-NOW at the same make. Since the searches end at the same
     point, Psion's state after them (killers, move lists) is the same
     in both, so this checks the whole session, not just each search.
3. **The `info` lines** of `go depth 6` in seven positions must be the
   same as psion-uci's (depth, score, PV; `tests/compare_depth.py`).
4. **psion-uci's UCI integration tests** (`tests/uci_test.py`), less
   those of the options the port does not have.

Results (2026-12-15): all pass.
- Step 2: 14 searches and 840,000 makes the same in both.
- Step 4: all 45 integration tests, in 46 s.

Until phase 8 (2026-12-15) the validation also replayed searches
recorded in psion-uci with the lifted code, and self-play games with
the harness ([lifter.md](porting/lifter.md), [harness.md](porting/harness.md)).

Between the validations, `make equiv` (`tests/equiv.py`) checks a change
in seconds without psion-uci: a UCI session of 30 searches at depth 5,
searched without timing (`$PSION_DETERMINISTIC`: no time waited added
to the book's random number, no clock), every make and `info` line the
same as in `tests/equiv.expected`. With `BASE=<revision>` it compares
with that revision's program instead and names the first make that
differs.
