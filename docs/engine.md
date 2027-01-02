# The engine

How the engine is built today: Richard Lang's engine of Psion Chess
2.13, in C. How it got there (a mechanical translation of the 8086 code,
then a rewrite routine by routine, each checked against it) is in
[porting/](porting/plan.md); the UCI program around it in
[uci.md](uci.md).

Strict (`psion_game_set_strict()`, the adapter's `--strict`), the
engine plays exactly as Psion 2.13 does: the same moves in the same
searches, make by make (`make validate` checks this against psion-uci,
`make equiv` against the program before a change). By default the
adapter turns strict off, which changes a few things that are not
Psion's search itself: each search stands on its own, the lines go to
the deepest ply, the bugs of [bugs.md](bugs.md) are fixed, a FEN's move
number counts (all in [strict-mode.md](strict-mode.md)). Its structure is
Lang's: his routines, his data and his control flow, with names and
types. Where each routine, variable and table is in Psion's code and data
segments, to read the code next to the disassembly, is in
[porting/addresses.md](porting/addresses.md).

## The parts

`psion_engine/` holds Lang's code and its interface header. The parity of a
byte, which his code uses to tell piece codes apart (the 8086's parity
flag), is a table in `vars_position.h`, and Psion's node count (its
writes of 0 to the search board) is counted in the board's writes
there.

| Part | Files |
|---|---|
| The interface | `psion_engine.h`, `words.c` (Psion's move words as the interface's moves) |
| The game | `game.c`, `helpers.c` |
| The search | `search.c`, `plies.c`, `ply.c`, `lines.c`, `rootlist.c`, `schedule.c`, `repeat.c`, `report.c` |
| Make and unmake | `makemove.c`, `attacks.c` |
| The move generator | `movegen.c` |
| Attacks and checks | `attacked.c`, `escape.c` |
| The evaluation | `evaluate.c`, `sliders.c`, `evalend.c` |
| The set-up before a search | `setup.c`, `tables.c`, `kings.c`, `pawns.c`, `board.c` |
| The opening book | `book.c` |
| The data | `names.h`, `vars_position.h`, `vars_searcher.h`, `vars_engine.h`, `engine.c`, `data.c`, `data.h` |

The routines the files call of each other are declared by subsystem:

| Header | What it declares |
|---|---|
| `board.h` | the attack tables' updates, the attack test, the squares' numbering, the search board from the game's (`attacks.c`, `attacked.c`, `helpers.c`, `board.c`) |
| `moves.h` | the move generator, make and unmake, the replies to a check, the history, repetitions and the random number (`movegen.c`, `makemove.c`, `escape.c`, `helpers.c`, `repeat.c`) |
| `eval.h` | the evaluation and the set-up of its tables (`evaluate.c`, `sliders.c`, `evalend.c`, `setup.c`, `tables.c`, `kings.c`, `pawns.c`) |
| `search.h` | the search's driver, the per-ply routines, the root moves and lines, the killers, the reports to the adapter (`search.c`, `plies.c`, `ply.c`, `rootlist.c`, `lines.c`, `report.c`) |
| `schedule.h` | the time per move, the iterations, the time used (`schedule.c`) |
| `book.h` | the opening book's move (`book.c`) |
| `words.h` | Psion's move words as `struct psion_move`, on a board of FEN letters (`words.c`) |

The data is declared in three headers, one for each part of the engine
(see [The globals](#the-globals)), each including the one before:
`vars_position.h` (the position, and what the parts share),
`vars_searcher.h` (the search's part), `vars_engine.h` (the engine's).
A file includes the smallest that it compiles with, so its includes
say which part it works on: `attacks.c`, `kings.c` and `sliders.c`
see the position only; the evaluation, the move generator and the
per-ply search the search's part; the game, the reports, the book,
the search's driver and the time the whole engine.

`data.c` is Lang's constant data, generated from Psion's files by
`tools/gendata.py`: his tables and the book as 18 named arrays
(`data_lines`, `data_pieces`, `data_rows`, `data_book`, ...), and `data.h`
declares them with the names of the places in them (`DATA_LINE_STEP`,
`DATA_PINS`, ...) as indices. Where Lang's layout interleaves tables
(the search's budgets, routines and level times; the pieces' and the pins'
rows; the slider steps, whose queen's begin inside the bishop's) they stay
one array. The pins' rows hold the sliders' and the knight's steps as an
index in `data_steps` where Lang's have an address; the bytes of his data
segment the engine never reads are left out. Where each table and name
was in his data segment: [data-tables.md](data-tables.md).

## The interface

`psion_engine.h` is the only contact with the adapter (`adapter/`).
[api.md](api.md) is the reference for each call; this section says how
the adapter uses them:

- **The engine** is a `struct psion_engine`, opaque to the adapter,
  made by `psion_engine_new()` and passed as the first argument of
  every call (`eng`). The engine has no global data of its own, and
  its calls out carry a context of the host's (below), so there can be
  any number of them in a process (phases 11 and 44 of the
  [plan](porting/plan.md)); the adapter makes one (`host_engine`,
  `adapter/host.c`).
- **The data:** `psion_engine_new()` gives the engine what Lang's data
  (`data.c`) holds at the start; the engine needs nothing else.
- **The game** (`game.c`) is a set of operations, and the adapter
  decides what comes next (phase 12 of the [plan](porting/plan.md)):
  - `psion_game_set_strict()`, once (the adapter's `--strict`);
  - `psion_game_set_position()`: a new game, a FEN set up;
    `psion_game_new()`, a new game alone;
  - `psion_game_think()`: Psion's move, not played, with the move to
    ponder on, its score and why the search ended;
  - `psion_game_play()`, a move of the game: the user's, or Psion's
    when right after `psion_game_think()`. The adapter plays the game's
    moves with it after each set-up;
  - `psion_game_status()`: whether the game is over, and why: Psion's
    own draw when strict, the rules otherwise (bugs 1, 6, 7).
- **The settings** of the searches to come: the level and easy mode,
  strict or not (`psion_game_set_strict()`), the book on or off
  (`psion_game_set_book()`), the moves to choose among
  (`psion_game_search_moves()`), the time in ms
  (`psion_game_time_given()`, `psion_game_time_ponderhit()` at a ponderhit),
  and for a search on its own the random number set
  (`psion_game_set_random()`; when strict, also the killers cleared,
  `psion_game_clear_killers()`).
- **The book:** `psion_book_moves()` gives its moves after a line from
  the start position; the adapter walks the book with it, for a FEN that
  is a book position (set up as the book's moves to it). A few lists
  have a move twice, each with its own continuations: the function gives
  the move once, and after it both entries' moves.
- **During a search:** the engine polls the adapter where Psion read
  its keyboard (`struct psion_callbacks`' `poll`: there the adapter reads its input, and stops
  the search with `psion_game_stop_think()`), and
  reports what it does (`struct psion_callbacks`, in the engine,
  `psion_engine_callbacks()`: an iteration or a
  root move begun, a new best line, a fail low or high).
  The adapter runs Psion's clock (the `time` callback, its own time in ms),
  and reads the search's state: the step, the deepest ply, the board,
  the nodes (`psion_game_nodes()`: the search's moves made; with `--strict`
  Psion's count, `psion_board_zero_writes()`).
- **Out:** the calls of `struct psion_callbacks`, in the engine
  (`psion_engine_callbacks()`), each with the context given to
  `psion_engine_new()`: the poll, each move made in a search
  (`make`: there the adapter also stops a search that does not poll), the
  time (`time`), and a notice of a case where Lang's code would go wrong and
  the engine went its own way (`notice`, only with `--strict`, as an
  audit trail of where the engine departs from Psion; each kind once per
  search or set-up: bugs 2 to 5 of [bugs.md](bugs.md)), and a fault, a case the engine can't go on from (`fault`,
  which does not return; without it the engine calls `abort()`). A
  member left 0 is not called. The engine's code reports a fault with
  what it has at hand (`engine_fault()`, `searcher_fault()`,
  `position_fault()`, `report.c`), which finds the engine from it.

## The data

All of it is in C objects (`vars_*.h`), 0 at the start but for the
little that Lang's data gives (`psion_engine_new()`, `engine.c`).

`struct psion_engine` is 30,608 bytes (on x86-64), nearly all of it the
searcher (`struct psion_searcher`, 29,888), laid out mostly as in Lang's
8086 program:

| Part | Bytes | What it is |
|---|---|---|
| `o_lists` | 13,688 | the search's move lists, one per ply: Lang's memory from 5B00h to 9074h, at its size and addresses (the lists' handles) |
| `pos` | 5,280 | the position: Lang's board with its attack tables (`o_board`, 1,606), the evaluation's tables (`o_tables`, 3,328), the piece lists (256) |
| `user_lists` | 3,894 | the user's move list (Lang's area for it) |
| `history` | 2,190 | the game's moves, for the repetition test (1,095 words, as in Psion) |
| `lines` | 1,536 | per root move, its line's first two moves, for the ponder move (not Lang's) |
| `undo`, `blocks` | 1,024, 256 | the undo stack, for taking moves back (not Lang's; `makemove.c`) |
| `long_lines` | 882 | the lines of up to 20 moves per ply, for the reports |
| the rest | about 800 | the root list, the bounds, the search's and the game's variables; outside the searcher the book's path and the game's board |

### The position

- **The board** (`CELL(eng, sq)`): Lang's 0x88-like board of words, a square
  being his byte: the row × 20h + the file × 2 (a8 = `00`, h1 = `EE`),
  as an int offset. A cell holds the piece's code and its slot's byte;
  guard rows surround the board, from -46h to 145h. All writes
  go through `set_cell()`, `set_piece()` and `set_slot()`, which count
  the writes of 0: Psion's node count, two a node, which psion-uci
  reports and `--strict` keeps. (By default the nodes are the moves
  made, counted by make.)
- **The piece lists** (`PIECES(side)`): 16 slots a side, the king's the
  last. A slot holds its evaluation handler, its move generator's
  handler (`enum eval_handler` and `enum gen_handler` in `names.h`), its
  square (`SQUARE_OF()`; `CAPTURED` for a captured piece) and its flags (the high byte the kind of attack, the low byte
  the value). `POSV(eng)->first` and `POSV(eng)->head` are each side's first slot
  in use and first slot after the pawns, by number.
- **The attack counts** (`ATTACKS(side, sq)`): per side and square, two
  bytes: pawns (40h each) and knights (1 each) in `near`, the king's and
  the other steps in `steps`. Make and unmake keep them up to date
  (`attacks.c`). **The sliders' attacks** (`RAYS(side, sq)`), written by
  the evaluation: the first piece a slider meets, and those behind it.
- **The balance** (`POSV(eng)->balance`, 8000h biased: material and
  position, kept by make), the pawns' masks by rank and file
  (`POSV(eng)->pawn_files`), the pawn structure's score kept between
  evaluations.

### Psion's move words

Psion's word for a move (the `make` callback's argument, the move lists,
the history, the book) is the from-square << 8 | the to-square, each
square as Psion's byte: the rank in bits 5–7, counted from the 8th, the
file in bits 1–3 (a8 = `00`, e4 = `88`, h1 = `EE`; see
[The position](#the-position)). The free bits 0 and 4 of each byte
mark the special moves, as Lang's generator makes them (`movegen.c`):

- **A capture:** the to-square + 1 (bit 0). For en passant, the to-square
  is the empty square the pawn moves to, + 1.
- **A double step or castling:** the from-square + 1 (bit 0).
- **A promotion:** the from-square + 0, 1, 10h or 11h, for a queen, a
  rook, a bishop or a knight.
- **In the history,** a pawn move also gets bit 4 of its to-square, so
  that any of the bits 0 and 4 (`& 1111h`) marks an irreversible move for
  the repetition test.

`& 0xEE` gives a byte's square alone. Decoding a word needs the
position: which piece moved, and for a promotion the pawn's side.

### Moves

- **An entry** (`struct entry`): four bytes, the move (the to- and
  from-square, with the bits 11h of the special moves), what was on the
  to-square and the flags (check, a move back, searched deeper, the
  ply's phase). Read and written with `entry_move()`, `entry_info()`,
  `ENTRY()`.
- **The move lists:** the search's lists grow down from their top, a ply's
  below its parent's; `LIST_BASE(p2)` is each ply's start. An entry is
  reached by its handle, a 16-bit number: the lists keep Lang's layout,
  because his code relies on it (a ply's list starts where its parent's
  ends, and the search writes just above that start). Their room is 2.5
  times his, which nothing in his code bounds (bug 3 in
  [bugs.md](bugs.md)). The user's list has a buffer of its own, larger
  than his too (bug 4).
- **The history** (`HIST(i)`): a word a ply, the game's moves and then
  the search's (`GAME(eng)->history_end` the next ply's index). The
  repetition test walks it back; the book compares it with its path.

### The search's variables

`SEARCH`: the killers (`KILLER(p2)`), the ply counter (`PLY2`, the ply
times 2), the lists' bases, the lines (`LINE(p2)`: the best line found
from each ply; `LONG_LINE(p2)`, a copy to the deepest ply for the
adapter), the set-up's counts and `VARS` (the window, the depth
budget, the random number). The list bases of the plies
beyond 12 share their words with the lines, as in Lang's memory, so
these keep his layout. The bounds (`BOUND(p2)`), the per-ply routines
(`PLY_ROUTINE(p2)`), the root moves' table (`ROOTS`) and the
sub-search's sorted list are arrays of their own. `STATE` holds the
search's state (the step, the side to move, the move
made last as an entry, the time targets), `GAME` the game's (the level,
the ply, the history's end).

### The evaluation's tables

Built before each search (`setup.c`): 0x88 tables by square of each
kind of piece and of the kings (`KNIGHTS` to `KINGS`; the value of a
side's piece on a square is at `AT(KNIGHTS, WHITE, SQ('f', 3))`), and
tables by an attack count or by a byte of file bits (`LEAST_VALUE` to
`FILES_AWAY`). They are reached by these handles (`eval8()`,
`eval16()`), because Lang's data holds them; `names.h` names them.

### Byte order

Any host: a word that Lang's code also reads as two bytes is kept as
its two bytes, low first (the entries, the cells, the attack counts,
the byte arrays), and a word kept as a `uint16_t` is only read as that
word. CI builds and checks the engine on s390x (big-endian) as on the
others.

### The globals

All of the engine's data is in one structure, `struct psion_engine`
(`vars_engine.h`, 37.0 KB), made by `psion_engine_new()` and
passed to every function that uses it, directly or through a callee,
as its first argument `eng` (phase 11 of the
[plan](porting/plan.md)). The macros below reach its members from
that argument (`STATE(eng)`, `CELL(eng, sq)`); each function is given
only the part of the engine it uses (below). Sizes in bytes, as built (v4.6, 64-bit
Linux).

The engine holds the search (`struct psion_searcher`), which holds the
position (`struct psion_position`), and a function takes the smallest
of the three that has what it uses:

- **The position:** the board and the attack counts, the piece lists,
  the position's variables, the side to move and the plies since the
  last irreversible move and the kings' values (`PSTATE`), the
  evaluation's tables and scratch, the count of zero writes. The attack tables and tests, the sliders'
  scans, the pawn and king tables' set-up, the square tables and the
  board's helpers take it (85 functions).
- **The search:** besides the position, the state, the per-ply
  routines, the search's variables, the game's variables and history,
  the move lists (the user's too), the bounds, the
  sorted list, the root moves, the undo stack and the adapter's
  handlers of the reports. Make and unmake, the generator, the
  evaluation, the plies' search, the quiescence, the sub-searches, the
  repetitions and the time schedule take it (128 functions).
- **The engine:** besides the search, the book and its path, the game's
  board, the move Psion's search found and whether
  it is the book's, whether the game is drawn, and the settings that are
  not Psion's (the moves to choose among, the book off). The game, the reports, the book, set-up,
  the search's driver and the public calls (`psion_game_*`) take it.

A function's part is its first argument, named by its type: `eng`
for the engine, `sr` for the search, `pos` for the position. The
accessors (`POSV(pos)`, `STATE(sr)`, `CELL(pos, sq)`,
`psion_o_lists(sr)` and the others) take the part as their first
argument, any of the three that holds the member (`PSION_POS()`,
`PSION_SEARCH()`, by `_Generic`). The engine is built with
`-Werror=incompatible-pointer-types`, so that a function cannot pass
its part where a larger one is wanted.

**Psion's variables** (the members, and the macros that reach them):

| Member | What it holds |
|---|---|
| `posv` (`POSV`) | the position's variables |
| `state` (`STATE`) | the search's state |
| `routines` (`psion_routines`) | the per-ply routines |
| `o_board` (`psion_o_board`) | the board, the attack counts |
| `o_tables` (`psion_o_tables`) | the evaluation's tables |
| `pieces` (`psion_pieces`, `PIECES`) | the piece lists |
| `roots` (`psion_roots`, `ROOTS`) | the root moves' table |
| `search` (`SEARCH`) | the search's variables |
| `bounds` (`psion_bounds`, `BOUND`) | the bounds of the plies 3 and on |
| `game` (`GAME`) | the game's variables |
| `history` (`psion_history`, `HIST`) | the history |
| `o_lists` (`psion_o_lists`) | the search's move lists |
| `user_lists` (`psion_user_lists`) | the user's move list |
| `book_path` (`psion_book_path`) | the book's path |
| `book` (`BOOK_VARS`) | the book's choice, the list's end |
| `o_game_board` (`psion_o_game_board`) | the game's board |
| `sorted` (`psion_sorted`) | the sub-search's sorted list |
| `scratch` (`SCRATCH`) | the generator's and the evaluation's scratch |

**Used in one file only** (members too, with macros of their names in
their files):

| Variable | File | Size | What it holds |
|---|---|---|---|
| `undo`, `nundo` | `makemove.c` | 8,192 + 4 | the undo stack (Lang's machine stack) |
| `blocks`, `nblocks` | `makemove.c` | 2,048 + 4 | where each make's block starts |
| `found`, `drawn` | `game.c` | 2, 4 | the entry of the move Psion's search found; whether the game is drawn |
| `reports` | `report.c` | 8 | the adapter's handlers of the reports |

**Constant:** Lang's tables (`data.c`, 8,604, of which the book 7,396) and small tables in `attacks.c`, `movegen.c` and `setup.c`.

In all about 38 KB written at run time.

## The game

`game.c` holds what is left of Lang's loop between searches: each
operation is straight code, and none waits.

- **A new game** (`new_game()`): the start position, the game's
  variables. **A FEN** (`set_up()`) is put on the game's board as his
  set-up mode does it (a piece's code with its colour), then his
  end of set-up mode: the piece lists, the side to move, the
  checks; his ILLEGAL POSITION is a failure to the caller. His set-up
  takes every position as at move 11; in the default mode the FEN's move
  number counts for the evaluation's opening term (`ply_offset`).
- **A move played** (`play()`): the user's found in the list of
  the legal moves (`user_entry()`; a promotion's piece as well),
  or Psion's; made, recorded in the history and on the game's
  board, then his repetition and fifty-move test. Its draw ends the
  game only when strict; otherwise the adapter decides draws by the
  rules (bug 1).
- **Psion's move** (`psion_game_think()`): the search.
- **The user's turn** (`users_turn()`), only with `--strict`:
  the legal moves scored with the sub-search, and the hint looked for
  (the move expected, or the book's). The hint is not used, but this
  leaves the killers and the random number as the user's turn does in
  Psion.

Until phase 12 this was his loop with his labels, driven by keys, as
psion-uci drives Psion.

## The search

`search_driver()` is called with the position set up:

1. **The set-up** (`setup_evaluation()`): the material and the
   phase of the game decide which tables to build (the opening, the
   middle game, the late middle game, an ending with or without pawns).
2. **The root moves** are generated and scored one ply deep by the
   sub-search; then the opening book (`book_move()`) may choose
   instead, unless the book is off or the moves to choose among are
   given (`go searchmoves`: the others are then left out of the root
   list).
3. **The iterations:** the time for the move (by the level's
   schedule, or the adapter's target and limit in ms), then for each iteration its step (from the time used against the time for the move),
   the per-ply table of the step (which routine each ply runs)
   and the window, and the iteration's search. A root
   move that fails high is moved first and the iteration searched again;
   a fail low reopens the window. The driver stops at a mate score, at
   the clock or MOVE-NOW, with one legal move, or at level 0 with a
   random choice among the best moves.

**An iteration's search** (`iteration_search()`) is a
depth-first search, a recursion of a few functions: `search_ply()`
tries the ply's first moves (`search_first()`), generates the others
(`generate_moves()`) and goes through them (`search_list()`); a move is
judged by the ply's routine (`judge_move()`) or goes deeper at once
(`search_move()`); `search_deeper()` goes down a ply, calls
`search_ply()` and restores the ply above; `move_scored()` compares the
score with the bounds. (Until phase 13 it was Lang's one routine, with
his labels, and his frames in an array.) At each ply the
moves are tried in his order: the recapture of the piece the last move
moved, the ply's killer (if it can be played:
`move_possible()`), then the generated moves. At the plies of the step
(`STATE(eng)->sorted_plies`) the **sub-search** makes each move and
asks the ply's routine about it, puts the ten best of those sent deeper
first in the list (sorted by their score) and marks the others done.
After each move made, **the ply's routine** (`plies.c`) evaluates the
position and decides, by its margins against the ply's bounds: the move
is done, to be searched deeper, or a cutoff. The routines differ by
their margins and by how they treat checks and threats; the deepest
plies are a quiescence of captures. Backing up, a score better
than the ply's bound becomes the new bound, the move the ply's killer
and the first move of its line (`new_bound()`). The search keeps
no transposition table; a repetition is scored as a draw.

### Paths the adapter does not reach

The adapter only uses the modes infinite and given (Lang's level
Infinite and level 11, with the adapter's times). Lang's code for the
rest stays, for experiments with Psion's own way of managing its time
over a game (phases 42 and 54 of the [plan](porting/plan.md)):

- **Psion's schedule** (`psion_game_time_per_move()`): 20 moves in 20
  times the time per move, then 10 moves in 10 times (`time_used()`,
  `psion_time_for_move()`, the clock account in `search_driver()`).
  Lang's levels 1 to 12 take the time per move from a table
  (`DATA_LEVEL_TIMES`) in Psion's seconds, which here would run 300
  times too fast; the interface's mode computes the same schedule in
  ms instead (`schedule_ms()`, `schedule.c`).
- **Level 0** (`psion_game_time_beginner()`): one iteration at step 3,
  then a move at random among the best (`random_move()`, by Psion's
  random number; wider in easy mode, which the interface does not set).
- **A level of its own** (`psion_game_time_step()`): one iteration, its
  step the level (`psion_next_iteration()`). An even step would reach
  Lang's per-ply routines for the even steps (`ROUTINE_EVEN_*`,
  `ply.c`, and the root list's rotation in `rootlist.c`), which were
  never ported, so the interface takes only odd steps.
- **A search that is not Psion's own** (`own_search` clear): the
  branches for it stay, though the driver always sets it.

## What a search inherits

A search depends on more than the position and the game's history:
some of Psion's data lives on from the searches before it, in the
same process, through new games too.

- **The killers** (`KILLER(p2)`, in `SEARCH`): a move a ply. The search
  writes them when a quiet move becomes a ply's new bound (`killer()`
  in `lines.c`, from `new_bound()`), and between iterations the best
  line goes over the killers of the plies 2 to 6 (`copy_line()`). When strict nothing clears them, not at a search's start
  and not at a new game: they are 0 only when the engine is made (or by
  `psion_game_clear_killers()`). In the default mode, `psion_game_think()`
  clears them before each search. The
  first iteration of a search tries each ply's killer right after the
  recapture, if it can be played there (`move_possible()`). So
  when strict the order of the moves, the tree and at times the move
  chosen depend on every search before it in the process. This is why a psion-uci
  session matches a fresh start only in its first game
  ([harness.md](porting/harness.md)), why `make validate` compares whole
  sessions ([uci.md](uci.md)), and why bug 1's crash could not be
  replayed ([bugs.md](bugs.md)).
- **The random number** (`VARS(eng)->random`): counted up at each of the
  user's turns (with `--strict`), by the book (`psion_random_next()`) and,
  with `--strict`, by Psion's clock while it waits for the user's move
  (the `time` callback read out of a search; the adapter gives no `time`
  callback under `$PSION_DETERMINISTIC`). By default `psion_game_think()`
  restores it after the search, so the book's draws don't carry over and
  the same search gives the same result; the adapter sets it before each
  search (`psion_game_set_random()`), for the book's variety. It chooses among the book's moves and,
  at level 0, among the best moves.
- **The time used** (`GAME(eng)->time_used`): the level's schedule counts
  it from move to move. This one is the game's by design.
- **The move lists' contents** (`psion_o_lists`): as the last search
  left them. Each ply's list is generated again before it is used, and
  no read of an old entry has been found; not checked in full.
Lang's code also keeps the list below Psion's move for a search begun
while pondering. The port does not ponder that way, never read it, and
no longer keeps it (phase 12).

Since phase 9 of the [plan](porting/plan.md) the UCI adapter by
default sets the first two again before each search, before Psion
looks in its book: the killers cleared
(`psion_game_clear_killers()`) and the random number set
(`psion_game_set_random()`): a fresh one each search, from a generator
seeded from the clock (since phase 30; from 9 to 29 a hash of the
position, which made the book's choice the same each time). The random
number decides only the book's choice (and at level 0, which the adapter
does not use), so apart from that a search depends only on the
position, the moves before it (the repetitions, the time used) and the
settings. Under `$PSION_DETERMINISTIC` (the equivalence checks) it is
the position's hash. The command line
option `--strict` leaves them as Lang's code does, for the comparisons with
psion-uci ([uci.md](uci.md)).

Set again by each search (or by the set-up before it), so not
inherited: the root's line (`LINE(2)`), the score the
iterations start from, the time flags, the pawn structure's score and
the evaluation's tables.

## Make and unmake

`make_move()` makes a move on the board, the piece lists, the
attack counts and the balance, and records each change on an undo stack
(the square and what was on it). It tests legality as it goes: a king's
move to an attacked square (and, in the default mode, next to the other
king: bug 2), a move that leaves the king on a
line to an enemy slider, castling through check, and, when the
side is in check, whether the move answers it. An illegal move
is taken back at once (make's result 0). It also records the move in the
history and recognizes a move back (the side's move two plies before,
taken back). `unmake_move()` takes the last block of
records off the undo stack. Both leave the value of Lang's BX, which the
search compares with the killer and the recapture as "the move tried
before": that comparison is part of Psion's search, so the value is
computed as his.

## The move generator

`gen_moves_except()` writes the moves of the side to move into
the ply's list, piece by piece in the order of the piece list (each
slot's generation handler), leaving out the killer and the recapture
already tried. King steps to attacked squares are left out here; the
rest of legality is make's.

## The evaluation

`evaluation()` scores the position after a move: the balance
kept by make, and what each piece adds. It runs the pieces' handlers in
the order of the piece lists (Lang's threaded code, here a loop over the
handler addresses): the sliders (`sliders.c`) scan their lines, adding
mobility and finding pins; the black king's handler finishes
(`evalend.c`): king safety, the pins found (their attacks off), the
pawn structure (by the pawns' masks), the exchanges on attacked pieces
(by the attack counts and the sliders' attacks: what each can lose),
and the score for the side to move with the largest threats. The
results go to the ply's routine (`struct eval`).

## The numbers of Lang's data

His data (`data.c`) refers to his tables, his piece handlers and his
per-ply routines by their addresses. `names.h` gives these numbers
names; the code uses only the names. Besides them, some 16-bit numbers
keep the values of his addresses:

- the handles of the moves' entries (`LIST_BASE`, `SEARCH_LIST_TOP`,
  `USER_LIST_TOP`, `LAST_MOVE`);
- what make and unmake leave behind for the search, which compares it
  with moves (`struct left` in `makemove.c`);
- the walk of the attack test, which can go past a piece list
  (`SLOT_AT()`, `at_word()`).

Where everything is in his program is in
[porting/addresses.md](porting/addresses.md).

## Lang's bugs

The bugs found in porting are described in [bugs.md](bugs.md). When
strict the engine keeps Psion's behaviour, bugs 1 and 2 included; by
default they are fixed (the repetitions by the rules, a king's move next
to the other king refused). Bugs 3 and 4, the move lists' room, are
fixed in both. One case Lang's code does not handle is handled in both:
a king captured deep in a search (what bug 2 leads to) is scored as lost
for its side, instead of running off the piece list (since v4.1).
