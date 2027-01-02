# The UCI front end

`./psion` is Psion Chess 2.13 as a UCI engine, like psion-uci, but with
the engine running in C (`psion_engine/`) instead of under DOSBox. It
started from psion-uci's behaviour: the same UCI commands, `info` lines,
time management and handling of positions. With `--strict` it still
plays exactly as psion-uci ([strict-mode.md](strict-mode.md)); by
default it differs where listed under "Differences from psion-uci",
below. It leaves out psion-uci's options for the emulated PC (`Cycles`,
`Speed`, `UCI_LimitStrength`, `UCI_Elo`, `--cycles`, `--speed`,
`--elo-options`), and `-d`: it needs none of Psion's files. It adds
`OwnBook` and `go searchmoves`. The program speaks xboard until it
receives `uci` ([xboard.md](xboard.md)).

## Psion's data

Psion's start-up leaves the engine's memory filled from two files:
`Chess2.ovl`'s data segment, and a block of `Chess7.ovl` at `4038`.
`tools/gendata.py` copies what the port needs into a generated file.
Which data is the engine's was found with a build of the program that
records the engine's reads of bytes that still have their value from
the file. That build ran psion-uci's integration tests, the seven test
positions to depth 6 and a 160-ply game with a clock, and read:

| Data | Bytes (non-zero) | Read by the engine |
|---|---|---|
| `0360`..`263F`: the per-ply and piece tables, the key table, the evaluation tables, the book | 8,928 | 99% |
| the rest of `Chess2.ovl`'s data segment (Psion's runtime data, file names, texts, buffers) | 3,142 | 1 byte (at `5A40`) |
| the block of `Chess7.ovl` (texts, key letters) | 1,942 | 10 bytes (the key letters) |

The first goes to `psion_engine/data.c` (Lang's; since phase 45 as named
tables, without the bytes only Psion's interface used). The others were carried too
(in `adapter/psion_data.c`) until phase 12: the key letters went with
the keys, and the byte at `5A40` is the end mark of the game's board,
which the engine now sets itself. So the program holds none of the data
of Psion's own code.

## How it works

psion-uci drives Psion with key presses, reads the game from Psion's
memory and the rest from its screen, while DOSBox runs Psion in real
time. The port has neither the keys nor the
screen:

- **The engine** (`psion_engine/game.c`) sets a position, finds Psion's move
  and plays a move, each a call that does it and returns
  ([engine.md](engine.md#the-game)); there is no game loop, and no keys
  (until phase 12 there were: Lang's loop, driven by the keys psion-uci
  presses). A search (`psion_game_think()`) does what the key `C` and
  Lang's loop do up to it, and returns the move without playing it: the
  next search sets the game from scratch anyway.
- **The game** is set from scratch for each new position and before
  each search (since phase 10 of the [plan](porting/plan.md)), by
  `psion_game_set_position()` (`psion_engine/game.c`), directly: a new game,
  a FEN through set-up's routines (`267A`: the piece lists, the checks);
  then `psion_game_play()` for each move, found among the legal ones and
  made and recorded as a typed move is (`2606`). With `--strict` a draw by repetition or the
  50 moves as Psion counts them ends the game there, as in Psion
  (otherwise the adapter decides by the rules: "The end of the game",
  below). With `--strict` the engine
  also scores the user's moves after each move and counts the random
  number up (`users_turn()`), as in psion-uci. Both leave the same
  position, history and piece slots: without `--strict`, the searches
  are the same either way.
  - A FEN is put on the game's board as set-up mode puts it: from a new
    game, the squares that keep the start position's piece keep its
    code, and so a king or rook its castling rights; the others get a
    piece's code as its letter gives it (`2621`). The engine chooses
    the squares from the castling rights, as psion-uci typed them in
    set-up mode (`kept_squares()` in `game.c`). Then `267A`, F3's end of set-up mode,
    builds the pieces' lists from the board, so the piece indices are
    those of psion-uci.
  - Each move is looked up in the user's list as Enter on its squares
    finds it (`0599`; a promotion's piece as the prompt takes it,
    `075C`) and played as a move typed (`2606`).

  psion-uci instead brings Psion's game to the GUI's by takebacks, new
  games and moves, each with F3 F3 first. Since Psion's takeback plays
  the game again from its start (`278D`), the pieces have the same
  slots either way, and the searches the same makes (`make validate`).
  The adapter follows the game through the engine's recording of each
  move (`0C26`), not through the board, and after setting up a
  position checks Psion's search board against the game.
- **The screen**, its messages and the cursor are gone. Mates and
  stalemates and draws the adapter asks the engine
  (`psion_game_status()`: by the rules, or with `--strict` Psion's;
  "The end of the game", below). It sets the time mode, only given or
  infinite (whether Psion's time rules apply;
  `psion_game_time_given()`, `psion_game_time_infinite()`).
- **The rules of chess** are the engine's. The adapter checks the GUI's
  moves, the moves of `go searchmoves` and a FEN by playing them out on
  an engine of its own (in the default mode, and not the one that plays),
  and takes the position keys for the book after a FEN from it
  (`chess.cpp`). The `info` lines are the engine's lines as they are,
  legal from the root and with the pieces of their promotions
  (docs/api.md).
- **The analysis** comes from psion-uci's `nodes.cpp`, which there sits
  in a DOSBox page handler that sees Psion's writes. Here the search
  reports what happens (`struct psion_callbacks`, `psion_engine/report.c`): an
  iteration begun, with its step and window; a root move begun; a new
  best line at the root; a fail low or high. The deepest ply reached
  (seldepth) the adapter asks for (`psion_game_deepest()`). For its own
  time management it gives the engine its target and limit before the
  search (`psion_game_time_given()`; while pondering
  `psion_game_time_ponder()`, which holds the search's clock at a quarter
  of the target, as psion-uci capped Psion's, and at the ponderhit
  `psion_game_time_ponderhit()`, which keeps those times and where the
  engine counts the time pondered itself; the ponder times are computed
  without the set-up's deduction, which is on the opponent's clock).

  Once a search has run for a second, the root move begun is sent at
  the next poll (`info depth D currmove M currmovenumber N`, `N` from 1
  in the iteration, again after a fail low). Not with `--strict`:
  psion-uci sent none.

  The node count is the moves the search made, not those refused (a
  king left in check; `psion_game_nodes()`, since phase 24). With
  `--strict` it is, as in psion-uci, the writes of 0 to the search
  board, two per node, about 3% more; the engine counts them
  (`psion_board_zero_writes()`). Until 2026-12-14 the adapter watched
  the writes itself (the machine model's write watch over
  `5A67`..`7161`), and depended on where they were kept.
- **During a search** the adapter takes over at every poll of
  the search (and every 1,024 makes, for a search that does not poll).
  There it does what psion-uci does at every tick:
  - it reads the input (`stop`, `ponderhit`, `isready`, `quit`; other
    commands wait until the search has ended);
  - it runs Psion's clock;
  - it sends the `info` lines;
  - it decides on MOVE-NOW, which it gives at that poll with
    `psion_game_stop_think()` (what the key `M` did there, `0662`: time
    up); for a search that does not poll, within 1,024 makes. psion-uci
    sets level 11 for that too, which the port does not need.
- **Psion's clock**: the engine reads the adapter's time in ms through
  the `time` callback (Lang's clock routine `0B7B`) at each poll, just
  before `poll`, and counts the time passed since the last reading. The
  engine polls once before each search too, so the time waited since the
  last search is counted there, as the user's. Psion
  counted its own seconds (1.044 s), in 16 bits, once per tick of its
  timer interrupt; psion-uci ran that clock 300 times as fast as the
  wall clock (less for long searches, to stay within 16 bits). Since
  phase 27 the search's time is in ms: Psion's decisions compare the
  time used with fractions of the normal time, so they are the same,
  only less coarse. The levels' own times per move are no longer used:
  the UCI searches are given their times.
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

  `adapter/chess.cpp` started as psion-uci's own file, less what only
  a program driving Psion's keyboard and screen needs (reading moves off
  the board, set-up keys, takebacks, the speed for `UCI_Elo`, the time
  rules of psion-uci's `--alt-tm`); it now also has the rules' draws
  (the engine's `psion_game_status()`), the FEN's move number and
  `searchmoves`.

Differences from psion-uci that a GUI can see:

- **Speed.** It is 10 to 17 times as fast: about 2M nodes per second in
  the middle game on the test machine (an Intel Core i5-1135G7).
- **Node counts in `info` lines.** psion-uci counts the nodes when it
  sends a line, once per emulated millisecond. The port sends a line at
  the first poll after Psion copied it, so its counts are closer to the
  moment the line was found.
- **No `--alt-tm`**, and of the `TM` options only those of the time
  Psion is given for a move (see above). `--tm-options` is kept for
  development and no longer listed in `--help`.
- **`OwnBook`** (default on): off, the engine searches every position,
  and a FEN in the book is not set up through the book's moves.
- **`go searchmoves`**: the search keeps only the legal moves given at
  the root, and the book is not used (`psion_game_search_moves()`). An
  illegal move given is reported with `info string`. With `--strict` the
  list is ignored, as in psion-uci.
- **The move to ponder on**: `bestmove` gives the last PV's second move,
  as psion-uci does; by default also after a book move (the book's
  reply), and when the move played is not the last PV's first (the
  reply of the last PV that began with it).
- **Each search on its own** (phase 9 of the
  [plan](porting/plan.md)). In psion-uci, as in Lang's code, the
  killers and the random number go on from search to search, so a
  search depends on the ones before it in the process, through new
  games too ([engine.md](engine.md#what-a-search-inherits)). The port
  by default starts each search with the killers of the start-up image
  (all empty) and a fresh random number, so that the same `position`
  and `go` give the same search whatever came before, but for the
  book's choice, which stays random (since phase 30; before it the
  random number was taken from the position). The command line
  option `--strict` gives psion-uci's behaviour. (Until 2026-12-22 it
  was the UCI option `Keep State`: as a command line option it holds for
  the whole process, and a GUI does not offer it to users who would
  expect it to make the engine stronger.)
- **Principal variations:** Lang's search keeps a line of 8 moves at
  most, from each ply up to ply 8. By default the engine keeps longer
  lines beside his, with the same writes, to the deepest ply
  (`LONG_LINE()` in `psion_engine/lines.c`; up to 20 moves), and the `info`
  lines show them; their first 8 moves are his line. His lines, which
  the search uses (the killers of the next iteration), are unchanged, so
  the searches are the same. With `--strict` the `info` lines show
  his 8 moves, as psion-uci does.
- **Promotions in principal variations:** psion-uci could not see the
  piece of a promotion in Psion's line, so it shows the first of q, n,
  r, b with which the rest of the line is possible. The engine's moves
  give the piece (the bits 11h of the from-square), and the `info` lines
  and the move to ponder on show it, also with `--strict`: an
  underpromotion in a line is no longer shown as a queen.
- **The end of the game.** Psion declares a draw after a move that
  repeats a position the third time, or after 100 plies without a
  capture or pawn move (`repeated_twice()`); its search does not know
  the 50-move rule. Its count of repetitions ignores the en passant and
  castling rights (bug 1 of [bugs.md](bugs.md)), and its set-up mode
  starts the 50 moves at 0, so that psion-uci ignores a FEN's halfmove
  clock. With `--strict` that is how the port ends a game
  (`info string Game over (Psion shows DRAW)`, `bestmove 0000`). By
  default Psion's verdict is ignored and the engine's
  `psion_game_status()` decides by the rules: a position the third time
  with the same side to move and the same en passant and castling rights
  (an en passant right only when a pawn can take legally), or 100 plies
  from the FEN's halfmove clock on, or a position in which neither side
  can mate by the material (`info
  string Draw by the rules (threefold repetition)`, `(fifty-move
  rule)`, `(insufficient material)`). It then searches and plays a
  move all the same, since a GUI may leave the draw to a claim (bug
  8): `bestmove 0000` only after a mate or a stalemate (`Game over
  (checkmate)`, `Game over (stalemate)`).
- **A FEN's move number.** Psion's set-up mode puts the game's ply at
  20 or 21, as at move 11, whatever the position, and the evaluation's
  opening term (`setup_opening_tables()`, the knights and bishops out,
  the centre pawns) counts from the ply: a FEN in the first ten moves
  was searched without it. That, not the order of the piece lists (which
  `setup_board()` builds from the board before every search, a game's
  as a FEN's), is why psion-uci searched a FEN differently from the same
  position reached by moves. By default the term counts from the FEN's
  move number (`ply_offset`, phase 26), move 1 taken as not known; a
  FEN then searches as the same position reached by moves, but for the
  repetitions of the game's earlier positions, which a FEN does not
  give.
- **A FEN in the book.** Psion's book follows the game's moves, so
  after a FEN it is not used. By default a FEN position that is in the
  book (or comes after the first move given, for a FEN with an en
  passant square) is set up as the start position and the book's moves
  to it (`book_start()` in `uci.cpp`, a walk with `psion_book_moves()`); then
  the book is used as after those moves, and the halfmove clock is the
  moves'.
- **Book moves** depend on the time Psion waited for the last key (the
  counter `714E`). By default the port takes a fresh random number
  before each search (from a generator seeded from the clock; the
  position's hash under `$PSION_DETERMINISTIC`), so the book's choices
  are random. With `--strict` the time the adapter waited counts
  Psion's number up, through Psion's clock, so its book choices are
  random too, though not the same as psion-uci's. With `--strict`, the random number also
  counts the passes of the input loop, which are not psion-uci's since
  the game is set from scratch without keys; so are the writes of 0000
  behind the node count, which can then differ from psion-uci's by
  one.

## A bug in Psion 2.13: a captured king

This is bug 2 of [bugs.md](bugs.md). By default the port fixes it: make
refuses a king move next to the other king. With `--strict` it is kept,
as below.

Psion lets a king move next to the other king when the square is
defended by another of its pieces: in its attack test (`1BD7`) the enemy
king does not count as an attacker of a square that is defended. Kings do not give check in Psion, so the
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
(in DOSBox, data run as code). The port does this instead, in both
modes:
- the evaluation (`psion_engine/evaluate.c`) scores the position as lost for
  the side whose king is gone;
- the move generator (`psion_engine/movegen.c`) ends that side's list without
  king moves;
- the engine reports it (`struct psion_callbacks`' `notice`), and the UCI program sends
  `info string Psion: a king was captured in the search ...` (the engine
  gives each kind of notice once per search).

Nothing else changes: searches that do not capture a king are the same,
make by make (`make validate`, `make equiv`).

The cause, how such a move reaches make (most likely the killer) and the
fix are in [bugs.md](bugs.md).

## Validation

`make ref` builds the reference: psion-uci, at the commit the patch was
made for, with `validation/reference.patch`. `make validate`
(`tests/validate.sh`) then runs:

1. **The unit tests** of the adapter's chess logic (`make check`,
   psion-uci's `test_chess.cpp`).
2. **The program:** one UCI session is sent to both
   (`tests/validate_uci.py`), with `--strict` for the port (as in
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

Results (2026-12-22): all pass.
- Step 2: 14 searches and 850,000 makes the same in both.
- Step 4: all 54 integration tests, in 53 s.

Until phase 8 (2026-12-15) the validation also replayed searches
recorded in psion-uci with the lifted code, and self-play games with
the harness ([lifter.md](porting/lifter.md), [harness.md](porting/harness.md)).

Between the validations, `make equiv` (`tests/equiv.py`) checks a change
in seconds without psion-uci: a UCI session of 30 searches at depth 5
with `--strict`, searched without timing (`$PSION_DETERMINISTIC`: no
no clock, so no time waited), every make
and `info` line the same as in `tests/equiv.expected`; then the same
session in the default mode (`--stateless`, 29 searches: the rules end
the game of king against king before a search), against `tests/equiv-default.expected`,
where the book's random number is the position's hash under
`$PSION_DETERMINISTIC`. With `BASE=<revision>` it compares with that
revision's program instead and names the first make that differs. CI
runs both on every platform, the big-endian one included.
