# The engine

How the engine is built today: Richard Lang's engine of Psion Chess
2.13, in C. How it got there (a mechanical translation of the 8086 code,
then a rewrite routine by routine, each checked against it) is in
[porting/](porting/plan.md); the UCI program around it in
[uci.md](uci.md).

The engine plays exactly as Psion 2.13 does: the same moves in the same
searches, make by make (`make validate` checks this against psion-uci,
`make equiv` against the program before a change). Its structure is
Lang's: his routines, his data and his control flow, with names and
types. The numbers in this note and in the code (`1C5C`, `5A6E`) are the
addresses of his routines and variables in Psion's code and data
segments; they are kept as names, so that the code can be read next to
the disassembly ([porting/code-map.md](porting/code-map.md)).

## The parts

`engine/` holds only Lang's code and its interface header; `support/`
the two things the engine uses that are not his (the parity of a byte,
which his code uses to tell piece codes apart, and the node count).

| Part | Files | Lang's routines |
|---|---|---|
| The interface | `psion_engine.h` | |
| The game loop | `game.c`, `helpers.c` | `23B5..28CF`, `055C..079F`, `0416..0C26` |
| The search | `search.c`, `plies.c`, `ply.c`, `lines.c`, `rootlist.c`, `schedule.c`, `repeat.c` | `0D92..1A51`, `0E84..0FFC`, `41A1..423E` |
| Make and unmake | `makemove.c`, `attacks.c` | `1BEE..2069`, `1EA4..1FB7` |
| The move generator | `movegen.c` | `30B0..33D8` |
| Attacks and checks | `attacked.c`, `escape.c` | `1B1D..1BED`, `206B..223C` |
| The evaluation | `evaluate.c`, `sliders.c`, `evalend.c` | `2974..30AF` |
| The set-up before a search | `setup.c`, `tables.c`, `kings.c`, `pawns.c`, `board.c` | `3407..3510`, `3679..4185` |
| The opening book | `book.c` | `4249..4372` |
| The data | `vars_position.h`, `vars_searcher.h`, `vars_engine.h`, `views.c`, `data.c` | |

The routines the files call of each other are declared by subsystem:

| Header | What it declares |
|---|---|
| `board.h` | the attack tables' updates, the attack test, the squares' numbering, the search board from the game's (`attacks.c`, `attacked.c`, `helpers.c`, `board.c`) |
| `moves.h` | the move generator, make and unmake, the replies to a check, the history, repetitions and the random number (`movegen.c`, `makemove.c`, `escape.c`, `helpers.c`, `repeat.c`) |
| `eval.h` | the evaluation and the set-up of its tables (`evaluate.c`, `sliders.c`, `evalend.c`, `setup.c`, `tables.c`, `kings.c`, `pawns.c`) |
| `search.h` | the search's driver, the per-ply routines, the root moves and lines, the killers, the writes the analysis follows (`search.c`, `plies.c`, `ply.c`, `rootlist.c`, `lines.c`, `analysis.c`) |
| `schedule.h` | the time per move, the iterations, the time used (`schedule.c`) |
| `game.h` | the game's board, the opening book (`helpers.c`, `book.c`) |

The data is declared in three headers, one for each part of the engine
(see [The globals](#the-globals)), each including the one before:
`vars_position.h` (the position, and what the parts share),
`vars_searcher.h` (the search's part), `vars_engine.h` (the engine's).
A file includes the smallest that it compiles with, so its includes
say which part it works on: `attacks.c`, `kings.c` and `sliders.c`
see the position only; the evaluation, the move generator and the
per-ply search the search's part; the game loop, the analysis, the book,
the search's driver and the time the whole engine.

`data.c` is Lang's constant data (the tables and the book, generated
from Psion's files by `tools/gendata.py`).

## The interface

`psion_engine.h` is the only contact with the adapter (`adapter/`):

- **The engine** is a `struct psion_engine`, opaque to the adapter,
  made by `psion_engine_new()` and passed as the first argument of
  every call (`eng`). The engine has no global data of its own, so
  there can be any number of them (phase 11 of the
  [plan](porting/plan.md)); the adapter makes one (`psion_io_engine`).
- **Loading:** `psion_engine_load()` takes the image of Psion's data
  segment as its start-up leaves it, which the adapter builds from
  Psion's files (`adapter/psionmem.c`); the engine copies its data out
  of it, and the bytes of Psion's interface it reads (the key letters
  and tables).
- **The game:** Lang's game loop runs only while the adapter calls it.
  Where Psion would wait for a key, the loop returns its state
  (`PSION_GAME_INPUT`, `_SETUP`, `_OVER`, `_PROMOTION`, `_SEARCH`,
  `_SEARCHED`), and the next call gives the key: `psion_game_new()`,
  `psion_game_enter(square)` (Enter on a square: a move is two),
  `psion_game_setup_put()`, `psion_game_take_back()` and the like. At
  `PSION_GAME_SEARCH` the interactive mode calls `psion_game_search()`,
  then `psion_game_play()` to play the move found. The UCI adapter uses
  two calls instead (phase 10 of the [plan](porting/plan.md)):
  `psion_game_set_position()` sets the game from scratch (directly;
  `psion_game_replay_position()` through the game loop, for `Keep
  State`), and
  `psion_game_think()` returns Psion's move without playing it.
- **During a search:** the engine polls the keyboard
  (`psion_host_poll()`: there the adapter reads its input, and stops
  the search with `psion_game_move_now()`), and
  reports what the analysis follows (`struct psion_analysis`: the
  iteration, the window, the ply, the line shown, the time targets).
  The adapter runs Psion's clock (`psion_game_clock_tick()`).
- **The game's end:** `psion_game_end()` says whether Psion considers
  the game over, and how (checkmate, stalemate, a draw), from the game
  loop's mode (`5A6A`). The UCI adapter asks it; it no longer follows
  the messages for it.
- **Out:** Psion's messages by number (`psion_host_message()`: the
  interactive mode shows them), each
  move made and each move recorded (`psion_trace_make()`,
  `psion_trace_move()`), a fault (`psion_fault()`) and a notice of a
  case Lang's code does not handle (`psion_notice()`).

## The data

All of it is in C objects (`vars_*.h`, `views.c`), filled from the
image at the start.

### The position

- **The board** (`CELL(eng, sq)`): Lang's 0x88-like board of words, a square
  being his byte: the row × 20h + the file × 2 (a8 = `00`, h1 = `EE`),
  as an int offset. A cell holds the piece's code and its slot's byte;
  guard rows (`FFFF`) surround the board, from -46h to 145h. All writes
  go through `set_cell()`, `set_piece()` and `set_slot()`: the writes of
  0 are the node count, as psion-uci counts nodes.
- **The piece lists** (`PIECES(side)`): 16 slots a side, the king's the
  last. A slot holds its evaluation handler, its move generator's
  handler (both Lang's code addresses, used as the names of the cases),
  its square (`SQUARE_OF()`: Lang's board address less `5B00`, so that
  the low byte and the differences are his; `CAPTURED` for a captured
  piece) and its flags (the high byte the kind of attack, the low byte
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

### Moves

- **An entry** (`struct entry`): four bytes, the move (the to- and
  from-square, with the bits 11h of the special moves), what was on the
  to-square and the flags (check, a move back, searched deeper, the
  ply's phase). Read and written with `entry_move()`, `entry_info()`,
  `ENTRY()`.
- **The move lists:** the search's lists grow down from `9074`, a ply's
  below its parent's; `LIST_BASE(p2)` is each ply's start. An entry is
  reached by its handle, Lang's address: the lists keep his layout,
  because his code relies on it (a ply's list starts where its parent's
  ends, and the search writes just above that start), and so does their
  capacity (bug 3 in [bugs.md](bugs.md)). The user's list (with the
  hint) and the list kept between searches have buffers of their own.
- **The history** (`HIST(i)`): a word a ply, the game's moves and then
  the search's (`GAME(eng)->history_end` the next ply's index). The
  repetition test walks it back; the book compares it with its path.

### The search's variables

`SEARCH`: the killers (`KILLER(p2)`), the ply counter (`PLY2`, the ply
times 2), the lists' bases, the lines (`LINE(p2)`: the best line found
from each ply), the set-up's counts and `VARS` (the window, the depth
budget, the random number, the line shown). The list bases of the plies
beyond 12 share their words with the lines, as in Lang's memory, so
these keep his layout. The bounds (`BOUND(p2)`), the per-ply routines
(`PLY_ROUTINE(p2)`), the root moves' table (`ROOTS`) and the
sub-search's sorted list are arrays of their own. `STATE` holds the
search's and the game loop's state (the step, the side to move, the move
made last as an entry, the time targets), `GAME` the game's (the level,
the ply, the history's end).

### The evaluation's tables

Built before each search (`setup.c`): 0x88 tables by square of each
kind of piece and of the kings (`6100..66FF`), and bytes by rank, file
and file masks (`6800..6DFF`). They are reached by Lang's addresses
(`eval8()`, `eval16()`): his data (the kinds' rows at `073E`) holds
their addresses as their names.

### Byte order

Any host: a word that Lang's code also reads as two bytes is kept as
its two bytes, low first (the entries, the cells, the attack counts,
the byte arrays), and a word kept as a `uint16_t` is only read as that
word. CI builds and checks the engine on s390x (big-endian) as on the
others.

### The globals

All of the engine's data is in one structure, `struct psion_engine`
(`vars_engine.h`, 26.6 KB), made by `psion_engine_new()` and
passed to every function that uses it, directly or through a callee,
as its first argument `eng` (phase 11 of the
[plan](porting/plan.md)). The old names below are accessors that take
that argument (`STATE(eng)`, `CELL(eng, sq)`); each function is given
only the part of the engine it uses (below). Sizes in bytes, as built (v4.3, 64-bit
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
  the move lists (the user's too), the kept list, the bounds, the
  sorted list, the root moves, the undo stack, the search's frames
  and the analysis's handlers. Make and unmake, the generator, the
  evaluation, the plies' search, the quiescence, the sub-searches, the
  repetitions and the time schedule take it (128 functions).
- **The engine:** besides the search, the display's cursor,
  the book and its path, the game's board and start position, the
  interface's bytes and the game loop's own (`LOOPV`: its mode, where a
  takeback stops, the user's side, two-player mode, the analysis
  display, what the status line shows). The game loop, the
  analysis's line, the book, set-up, the search's driver and the public calls
  (`psion_game_*`) take it.

A function's part is its first argument, named by its type: `eng`
for the engine, `sr` for the search, `pos` for the position. The
accessors (`POSV(pos)`, `STATE(sr)`, `CELL(pos, sq)`,
`psion_o_lists(sr)` and the others) take the part as their first
argument, any of the three that holds the member (`PSION_POS()`,
`PSION_SEARCH()`, by `_Generic`), and so does `psion_place()`, which
reaches only the regions of the part it is given: a constant address
beyond them does not compile. The engine is built with
`-Werror=incompatible-pointer-types`, so that a function cannot pass
its part where a larger one is wanted.

Lang's state (`STATE`, 5A62..5A85) and game variables (`GAME`,
7256..7269) mixed the three: their fields that are the position's
(`struct pos_state`) or the game loop's (`struct loop_vars`) are in
those parts, loaded from their addresses, and the two structures keep
their places as `unused_` fields, so that Lang's addresses of the
others (the move made last at 5A6E, the game loop's entry at 5A80) hold.

**Psion's variables** (members of the same names without `psion_`,
filled from the image by `psion_engine_load()`):

| Object | Size | Lang's addresses | What it holds |
|---|---|---|---|
| `psion_posv` (`POSV`) | 32 | 5A42..5A61 | the position's variables |
| `psion_state` (`STATE`) | 36 | 5A62..5A85 | the search's and the game loop's state |
| `psion_routines` | 40 | 5A92..5AB9 | the per-ply routines |
| `psion_o_board` | 1,606 | 5ABA..60FF | the board, the attack counts |
| `psion_o_tables` | 3,328 | 6100..6DFF | the evaluation's tables |
| `psion_pieces` (`PIECES`) | 256 | 6700..67FF | the piece lists |
| `psion_roots` (`ROOTS`) | 508 | 6E00..6FFB | the root moves' table |
| `psion_search` (`SEARCH`) | 356 | 6FFE..7161 | the search's variables |
| `psion_bounds` (`BOUND`) | 44 | 704A..7075 | the bounds of the plies 3 and on |
| `psion_o_start_position` | 64 | 7216..7255 | the game's start position |
| `psion_game` (`GAME`) | 20 | 7256..7269 | the game's variables |
| `psion_history` (`HIST`) | 2,190 | 7272..7AFF | the history |
| `psion_o_lists` | 5,496 | 7B00..9077 | the search's move lists |
| `psion_user_lists` | 3,960 | 9100..A077 | the user's move list |
| `psion_kept` | 512 | | the list kept between searches |
| `psion_book_path` | 64 | 8878..88B7 | the book's path |
| `psion_book` | 4 | 2640..2643 | the book's choice, the list's end |
| `psion_o_game_board` | 66 | 5A00..5A41 | the game's board |
| `psion_display` | 6 | 0352..0357 | the cursor's square |
| `psion_sorted` | 44 | 03DC..0407 | the sub-search's sorted list |
| `psion_scratch` | 14 | 06FC..0709 | the generator's and the evaluation's scratch |

**Lang's addresses** still pick the object for the code that computes
them (`psion_place()`, `ENTRY()`), by comparing with each region's
range: chosen by the compiler for a constant address. The 64 KB table
that mapped every address to its region (`psion_region_of`,
`psion_region_delta`) is gone since phase 11.

**Once static to a file** (now members too, with macros of the old
names in their files; the game loop's state is `loop_state`):

| Variable | File | Size | What it holds |
|---|---|---|---|
| `undo`, `nundo` | `makemove.c` | 8,192 + 4 | the undo stack (Lang's machine stack) |
| `blocks`, `nblocks` | `makemove.c` | 2,048 + 4 | where each make's block starts |
| `frames`, `nframes` | `search.c` | 1,024 + 4 | the search's frames (Lang's machine stack) |
| `state` | `game.c` | 4 | the game loop's state (`PSION_GAME_...`) |
| `typed`, `psion_entry`, `psion_found` | `game.c` | 2, 2, 4 | the move typed, Psion's move and whether it found one |
| `prompt` | `game.c` | 12 | what Lang's code kept on the stack at the promotion prompt |
| `an` | `analysis.c` | 8 | the adapter's analysis callbacks |
| `image` | `views.c` | 8 | the constant start-up image the engine was loaded from: Psion's interface bytes (`psion_ui8()`) are read from it |

**Constant:** `psion_engine_data` (`data.c`, 8,928: Lang's start-up
data), `regions` (`views.c`: the image's regions and their objects)
and small tables in `attacks.c`, `movegen.c` and `setup.c`.

In all about 30 KB written at run time (95 KB until the map of addresses went in phase 11).

## The game loop

`game.c` is Lang's loop between searches, with his labels: a new game
(the start position, `23B5`/`23D1`), a move played (`240B`): the
repetition and fifty-move test (`41A1`), then whose turn it is. At
Psion's turn the loop returns `PSION_GAME_SEARCH`. At the user's it
generates the legal moves into the user's list, scores them with the
sub-search (for the hint: the move expected, or the book's), and waits
for a key (`2597`). A move is typed with Enter on its from- and
to-square (`0599`), a promotion at its prompt (`0703`); set-up mode
puts pieces on squares (`2621`) and sets the position up when it is
left (`267A`); a takeback plays the game again from its start (`278D`).
A key comes back as Lang's AL with his zero and sign flags (`struct
key`), as his loop dispatched on them.

## The search

`search_driver()` (`0FFD`) is called with the position set up:

1. **The set-up** (`setup_evaluation()`, `3679`): the material and the
   phase of the game decide which tables to build (the opening, the
   middle game, the late middle game, an ending with or without pawns).
2. **The root moves** are generated and scored one ply deep by the
   sub-search; then the opening book (`book_move()`, `4249`) may choose
   instead.
3. **The iterations:** the time for the move (`0EB1`, by the level's
   schedule), then for each iteration its step (`0F46`: a row of the
   table at `0408`, from the time used against the time for the move),
   the per-ply table of the step (`195B`: which routine each ply runs)
   and the window (`0FD8`), and the iteration's search (`1267`). A root
   move that fails high is moved first and the iteration searched again;
   a fail low reopens the window. The driver stops at a mate score, at
   the clock or MOVE-NOW, with one legal move, or at level 0 with a
   random choice among the best moves.

**An iteration's search** (`iteration_search()`, `1267`) is a
depth-first search with Lang's frames in a C array. At each ply the
moves are tried in his order: the recapture of the piece the last move
moved (`136C`), the ply's killer (`13AC`, if it can be played:
`move_possible()`), then the generated moves. At the plies of the step
(`STATE(eng)->sorted_plies`) the **sub-search** (`0D92`) makes each move and
asks the ply's routine about it, puts the ten best of those sent deeper
first in the list (sorted by their score) and marks the others done.
After each move made, **the ply's routine** (`plies.c`) evaluates the
position and decides, by its margins against the ply's bounds: the move
is done, to be searched deeper, or a cutoff. The routines differ by
their margins and by how they treat checks and threats; the deepest
plies are a quiescence of captures (`1821`). Backing up, a score better
than the ply's bound becomes the new bound, the move the ply's killer
and the first move of its line (`new_bound()`, `17BC`). The search keeps
no transposition table; a repetition is scored as a draw (`41B5`).

## What a search inherits

A search depends on more than the position and the game's history:
some of Psion's data lives on from the searches before it, in the
same process, through new games too.

- **The killers** (`KILLER(p2)`, in `SEARCH`): a move a ply. The search
  writes them when a quiet move becomes a ply's new bound (`killer()`
  in `lines.c`, from `new_bound()`), and between iterations the best
  line goes over the killers of the plies 2 to 6 (`copy_line()`,
  `1192`). Nothing clears them, not at a search's start and not at a
  new game: only `psion_engine_load()` sets them, from the image. The
  first iteration of a search tries each ply's killer right after the
  recapture, if it can be played there (`move_possible()`, `1A51`). So
  the order of the moves, the tree and at times the move chosen depend
  on every search before it in the process. This is why a psion-uci
  session matches a fresh start only in its first game
  ([harness.md](porting/harness.md)), why `make validate` compares whole
  sessions ([uci.md](uci.md)), and why bug 1's crash could not be
  replayed ([bugs.md](bugs.md)).
- **The random number** (`VARS(eng)->random`): counted up while the game
  loop waits for input, by the book (`psion_random_next()`) and by the
  time waited that the adapter adds (`psion_game_add_random()`; not
  under `$PSION_DETERMINISTIC`). It chooses among the book's moves and,
  at level 0, among the best moves.
- **The time used** (`GAME(eng)->time_used`): the level's schedule counts
  it from move to move. This one is the game's by design.
- **The move lists' contents** (`psion_o_lists`): as the last search
  left them. Each ply's list is generated again before it is used, and
  no read of an old entry has been found; not checked in full.
- **The kept list** (`psion_kept`): after Psion's move, the list below
  it is kept, and a search that starts with no move entered since
  takes its root list from it (`search_driver()`). That was for
  Psion's own pondering, which this engine does not support: entering
  the next move clears it (`KEPT_MARK`), so it does not reach a search
  here.

Since phase 9 of the [plan](porting/plan.md) the UCI adapter by
default sets the first two again before each search, before Psion
looks in its book: the killers as in the start-up image
(`psion_game_clear_killers()`: all 0) and the random number from the
position (`psion_game_set_random()`, a hash of the board and the side
to move). A search then depends only on the position, the moves before
it (the repetitions, the time used) and the settings. The UCI option
`Keep State` leaves them as Lang's code does, for the comparisons with
psion-uci ([uci.md](uci.md)).

Set again by each search (or by the set-up before it), so not
inherited: the root's line and the hint (`LINE(2)`), the score the
iterations start from, the time flags, the pawn structure's score and
the evaluation's tables.

## Make and unmake

`make_move()` (`1C5C`) makes a move on the board, the piece lists, the
attack counts and the balance, and records each change on an undo stack
(the square and what was on it). It tests legality as it goes: a king's
move to an attacked square (`1B69`), a move that leaves the king on a
line to an enemy slider (`1DBF`), castling through check, and, when the
side is in check, whether the move answers it (`1C22`). An illegal move
is taken back at once (make's result 0). It also records the move in the
history and recognizes a move back (the side's move two plies before,
taken back: `1E68`). `unmake_move()` (`1FB8`) takes the last block of
records off the undo stack. Both leave the value of Lang's BX, which the
search compares with the killer and the recapture as "the move tried
before": that comparison is part of Psion's search, so the value is
computed as his.

## The move generator

`gen_moves_except()` (`30B4`) writes the moves of the side to move into
the ply's list, piece by piece in the order of the piece list (each
slot's generation handler), leaving out the killer and the recapture
already tried. King steps to attacked squares are left out here; the
rest of legality is make's.

## The evaluation

`evaluation()` (`2974`) scores the position after a move: the balance
kept by make, and what each piece adds. It runs the pieces' handlers in
the order of the piece lists (Lang's threaded code, here a loop over the
handler addresses): the sliders (`sliders.c`) scan their lines, adding
mobility and finding pins; the black king's handler finishes
(`evalend.c`): king safety, the pins found (their attacks off), the
pawn structure (by the pawns' masks), the exchanges on attacked pieces
(by the attack counts and the sliders' attacks: what each can lose),
and the score for the side to move with the largest threats. The
results go to the ply's routine (`struct eval`).

## Lang's addresses left

On purpose, where they are the data's own numbering:

- the move entries' handles and `LIST_BASE`, and the user's list's
  handles (his addresses + `2400h`);
- the evaluation's tables (his data names them by address);
- the values of BX after make and unmake (compared with moves);
- the addresses of his constant data (`data8()`, `V_LEVEL_TIMES`) and
  of Psion's interface bytes (`psion_ui8()`).

## Lang's bugs

The engine keeps Psion's behaviour, bugs included; they are described,
with fixes proposed for later, in [bugs.md](bugs.md). One case Lang's
code does not handle is handled: a king captured deep in a search (bug
2) is scored as lost for its side, instead of running off the piece
list (since v4.1).
