# The engine's interface

This is a reference for programs that use the Psion engine
(`psion_engine/`, built as `libpsionengine.a`) through its interface,
`psion_engine/psion_engine.h`. The UCI program in `adapter/` is one such
program. [engine.md](engine.md) explains the inner workings of the engine
and the current document explains how to use it.

A complete example is [`tests/unit/example.c`](../tests/unit/example.c).
`make check` builds and runs it.

## Overview

- **An engine** is an opaque struct named `psion_engine`. It is created
  and initialized via `psion_engine_new()`. Every api call takes an engine as its first argument.
  The api has no mutable global data so a program can use any
  number of engines at the same time.
- **Api calls are synchronous.** No api call waits for input or starts a
  thread. While searching, the engine communicates
  with the caller through callbacks, executed in the same thread.
  A search continues until a stop condition is met or until
  the caller stops it from a callback. 
- **The engine is completely deterministic.** It has no clock and no
  randomness of its own. The caller tells it how much time has passed
  via `psion_game_clock()`, typically from the `poll` callback, and it passes
  the random number  used for selecting book moves via `psion_game_set_random()`.
  Thus, given the same sequence of calls, an engine
  searches exactly the same way.
- **Error handling.** Illegal arguments are handled gracefully by the api. If the engine
 crashes or invokes the `fault` callback then that's a bug. Interesting or unusual events
 are reported via the notice callback.

A typical search:

```c
struct psion_engine *eng = psion_engine_new();
psion_game_set_strict(eng, 0);
psion_set_host(eng, &host, ctx);           /* the callbacks */

psion_game_set_position(eng, setup, moves, n);
psion_game_time_infinite(eng);             /* the caller stops it */
psion_game_clear_killers(eng);             /* a search on its own */
psion_game_set_random(eng, r);
struct psion_move move;
int result = psion_game_think(eng, &move);  /* the callbacks run in here */
```

## Squares and moves

**Squares** A square with file `f` (0 = a) and rank `r` (0 = rank 1) is
numbered `(7 - r) * 8 + f`. Thus a8 = 0, b8 = 1, …, h8 = 7, a7 = 8, …, h1 = 63.
This numbering is used in the structs `psion_move` and `psion_setup`.


**Moves** are represented by the struct
`psion_move`:

```c
struct psion_move {
    uint8_t from, to;      /* square numbers */
    uint8_t promotion;     /* 'Q', 'R', 'B', 'N', or 0 */
};
```
where castling is represented by the king's move (like e1g1).
The only exception is the move callback argument for `make` which uses
Psion's internal 16-bit encoding. Decoding
millions of moves a second would slow the search too much.

**Scores** in the reports, are for the side to move. To obtain
the centipawn score use `((int)score - 0x8000) * 100 / 24`.

## Making an engine

`struct psion_engine *psion_engine_new(void)`
: Creates the engine and sets it up for a new game. Returns `NULL` if the memory
  allocation fails.

`void psion_engine_free(struct psion_engine *eng)`
: Frees the engine.

`void psion_game_set_strict(struct psion_engine *eng, int strict)`
: In strict mode (`strict != 0`) the engine behaves almost
  exactly like Psion 2.13. Only three very rare issues with Psion's search
  that could lead to an engine crash or freeze have been fixed. In non-strict mode
  (`strict = 0`) some further small bugs and quirks in the interaction
  of Psion's search with its environment have also been fixed. See
  [Changes](../README.md#Changes).
  
## Setting up the game

`int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup, const struct psion_move *moves, int n)`
: Sets the game from scratch: a new game, the position `setup` (or the
  start position if `setup` is `NULL`), then the `n` moves played. Returns
  the number of moves played. That's fewer than `n` if a move isn't legal or,
  when strict, the game is drawn as Psion counts it, and -1 if Psion doesn't take the
  position (for example one without a king, or with a pawn on the
  first or last rank), or if the input is wrong: `n` below 0, `plies`
  below -1, `halfmoves` below 0, or `castling` with bits other than the
  four rights. The engine then holds a new game from the start
  position. Wrong input is refused, not corrected; the exceptions are a
  castling right whose king and rook aren't on their squares, and an en
  passant square that no pawn can take, which are dropped (see the
  fields).

  In strict mode, after each step the engine also does what Psion did at
  the start of the user's turn: it scores the legal moves and asks the
  book for a hint. This changes the killer moves and the random number,
  as in psion-uci. In non-strict mode, it doesn't.

```c
struct psion_setup {
    char piece[64];      /* a FEN letter per square number, 0 for empty */
    int white;           /* 1: White to move */
    unsigned castling;   /* PSION_CASTLE_WK | _WQ | _BK | _BQ */
    int ep;              /* the en passant square (square number), -1 for none */
    int plies;           /* the game's plies before it, -1 if not known */
    int halfmoves;       /* the halfmove clock, 0 if not known */
};
```

  The fields are those of a FEN:

  - `castling`: the rights, `PSION_CASTLE_WK` and `PSION_CASTLE_WQ` for
    White's castling short and long, `PSION_CASTLE_BK` and
    `PSION_CASTLE_BQ` for Black's. A right whose king and rook aren't on
    their squares (e1 or e8, and h1, a1, h8 or a8) is dropped, and the
    position is set up without it: wrong rights never make
    `psion_game_set_position()` refuse a position.
    `psion_game_get_position()` gives the rights kept.
  - `ep`: the square a pawn passed with a double step, as in a FEN. Psion
    takes en passant only from the last move played, so the engine sets
    up the position before the double step and plays it. That move
    isn't reported to the host's `move` callback, nor counted in the
    return value. If no pawn can take, the square is ignored. If it
    doesn't fit the position (not on the 3rd or 6th rank, no pawn beyond
    it, or squares not empty), `psion_game_set_position()` returns -1.
  - `plies`: the number of half-moves before the position, from a FEN's
    move number: `(move - 1) * 2`, plus 1 if Black is to move. The UCI
    program gives -1 for move 1, since FENs not taken from a game mostly
    say "1". In non-strict mode, the evaluation's opening term counts from it.
    Psion's set-up mode took every position as at move 11.
  - `halfmoves`: a FEN's halfmove clock, the half-moves since the last
    capture or pawn move. Only `psion_game_status()`'s fifty-move rule
    uses it, when not in strict mode; the search doesn't. Counted on after each
    move, it stops at `INT_MAX`, as `plies` does in
    `psion_game_get_position()`.

  The engine sets the position up as psion-uci typed it into Psion's
  set-up mode, so that strict searches are psion-uci's. With any
  castling right, every square that is as in the start position keeps
  the start position's piece, and with it a king's or a rook's castling
  rights; a rook without its right doesn't. Every other square gets the
  piece in `piece`. The start position with White to move and all four
  rights is set up as a new game.

`void psion_game_get_position(struct psion_engine *eng, struct psion_setup *position)`
: The game's position, as a setup that `psion_game_set_position()`
  would set up again:

  - `piece`: the pieces, as FEN letters, 0 for an empty square.
  - `white`: the side to move.
  - `castling`: a right for each king and rook on their squares that
    haven't moved.
  - `ep`: after a pawn's double step, the square it passed, if a pawn
    of the other side stands beside it; -1 otherwise.
  - `plies`: the half-moves since the start of the game, or since a set-up
    position's `plies` plus the moves played since. -1 if the set-up's
    `plies` were -1.
  - `halfmoves`: the halfmove clock, the half-moves since the last
    capture or pawn move: the set-up's `halfmoves` counted on, or 0 at
    a new game.

  Call it between searches. During a search it gives the search's
  position.

`void psion_game_new(struct psion_engine *eng)`
: A new game from the start position, as Psion starts one, without the
  user's turn that `psion_game_set_position()` has when in strict mode.

`int psion_game_play(struct psion_engine *eng, const struct psion_move *move)`
: Plays a move in the game. Returns 0 if it isn't legal.

`void psion_game_play_found(struct psion_engine *eng)`
: Plays the move the last `psion_game_think()` found, if the game
  hasn't changed since; otherwise it does nothing. With
  `psion_game_play()`, for a program that plays a game on from move to
  move instead of setting the position before each search. The UCI
  program does the latter.

`int psion_game_drawn(struct psion_engine *eng)`
: Whether the last move played made a draw by repetition or the 50
  moves, as Psion counts them. Only in strict mode does Psion's repetition
  test ignore castling and en passant rights ([bugs.md](bugs.md),
  bug 1). Not strict it is always 0; `psion_game_status()` gives the
  draw by the rules.

`enum psion_game_status psion_game_status(struct psion_engine *eng)`
: Psion's idea of the game, as its game loop saw it: `PSION_GAME_ON`;
  `PSION_GAME_CHECKMATE` or `PSION_GAME_STALEMATE` when the side to
  move has no legal move, told apart by whether it is in check; or a
  draw, by its reason: `PSION_GAME_REPETITION` (threefold repetition),
  `PSION_GAME_FIFTY` (the fifty-move rule) or `PSION_GAME_MATERIAL`
  (insufficient material when not in strict mode). It changes nothing: the moves
  are tried with Lang's make and taken back, without calling the `make`
  callback or counting anything. The UCI program ends its games with
  it.

  When not in strict mode, the draw follows the rules. Psion's repetition test is
  used, but a position counts as the same only with the same castling
  and en passant rights (an en passant right only when the capture is
  legal), and the fifty moves are counted from the
  FEN's halfmove clock (`halfmoves`), reset only by a capture or a pawn
  move. A mate stands, even on the hundredth half-move. A dead position
  by the material is a draw too: kings only, or with a single knight or
  bishop, or with bishops only, all on squares of one colour.

  When in strict mode, it is Psion's draw, as its game loop had it: its repetition
  test ignores the rights ([bugs.md](bugs.md), bug 1), its fifty moves
  count from the set-up and also start again after castling (bug 6), it
  knows no draw by insufficient material (bug 7), and a draw is reported
  before a mate.

## Searching

`int psion_game_think(struct psion_engine *eng, struct psion_move *move)`
: Searches the game's position for the side to move, and gives the
  move found in `*move`, without playing it. Returns 1 with a move, 0
  if there is none (the side to move is mated or stalemated), or -1
  in strict mode and Psion's draw has ended the game (then Psion doesn't
  search). When not in strict mode, a drawn position is searched like any other: a
  caller that wants the game to end at a draw asks
  `psion_game_status()` first, as the UCI program does. From the book,
  the move comes at once. After the search the board holds the game's
  position again.

`enum psion_search_end psion_game_search_end(struct psion_engine *eng)`
: Why the last `psion_game_think()` ended:
  - `PSION_END_BOOK`: the move is the book's.
  - `PSION_END_STOPPED`: the caller stopped it (`psion_game_move_now()`).
  - `PSION_END_TIME`: Psion's own time management ended it.
  - `PSION_END_COMPLETE`: it searched all it can. Either an iteration
    searched nothing below the root (every root move repeats a
    position), or the deepest step, 1Bh, is done. When not in strict mode,
    where at level Infinite Psion iterates on until it is stopped, as
    it always did.
  - `PSION_END_NONE`: no search (no legal move, or the game drawn).

  A search that ends before the caller wants a move (UCI's `go
  infinite`, or pondering) has its move kept until it's wanted; the
  UCI program sends `bestmove` only after `stop` or `ponderhit`, as it
  does for a book move.

`void psion_game_move_now(struct psion_engine *eng)`
: Stops the search ("time up"): it ends at its next check and
  `psion_game_think()` returns the best move so far. Call it from a
  callback, `poll` or `make`.

`int psion_game_book_reply(struct psion_engine *eng, struct psion_move *move)`
: When the move found was the book's: plays it, and gives the book's
  reply to it in `*move`, a move to ponder on. Returns 0 if the move
  wasn't the book's or the book has no reply. The game is then a move
  on, and the random number drawn on: set the position again before
  the next search.

`int psion_game_search_moves(struct psion_engine *eng, const struct psion_move *moves, int n)`
: The moves the next searches choose among (UCI's `go searchmoves`):
  `n` legal moves, at most `PSION_SEARCH_MOVES_MAX` (256). `n = 0` for
  all moves, the default. With moves given, the book isn't asked.
  Returns 1, or 0 if `n` is below 0 or above `PSION_SEARCH_MOVES_MAX`;
  then the search moves stay as they were.

`void psion_game_set_book(struct psion_engine *eng, int on)`
: Whether a search may play the book's move. On for a new engine.

### A search on its own

Psion carries its killer moves and its random number from one search to
the next, so a search depends on all those before it. To make a search
depend only on its position, call these before each
`psion_game_think()`. The UCI program does, except with `--strict`.

`void psion_game_clear_killers(struct psion_engine *eng)`
: Clears the killer moves, as a new engine has them.

`void psion_game_set_random(struct psion_engine *eng, uint16_t n)`
: Sets Psion's random number. It decides only the book's choice among
  its moves (and the move at level 0). A fresh random value gives a
  varied choice; a fixed one a repeatable search.

`void psion_game_add_random(struct psion_engine *eng, uint16_t n)`
: Adds to the random number, as Psion counted it up while it waited for
  a key in strict mode.

## Time

The engine measures nothing itself: the caller feeds it the time passed
with `psion_game_clock()`. One of three modes decides when a search
ends; it holds for the searches to come, and a new engine's is
infinite.

`void psion_game_time_infinite(struct psion_engine *eng)`
: The caller decides: the search runs until the caller calls
  `psion_game_move_now()`, for a fixed time, depth or number of nodes,
  or until it is complete (`psion_game_search_end()`). This is how the
  UCI program runs `go movetime`, `depth`, `nodes` and `infinite`.

`void psion_game_time_given(struct psion_engine *eng, uint32_t target, uint32_t limit, uint32_t cap)`
: Psion decides, with the caller's times, in ms: the time to aim for
  and the most to use. Psion starts no new iteration once half the
  target is used, and stops at the limit. The search's time counts up
  to `cap` at most (`PSION_NO_CAP`: no cap). A cap is for pondering:
  the time thought on the opponent's clock counts only so far, until
  `psion_game_time_ponderhit()`. This is how the UCI program plays with
  a clock; [uci.md](uci.md) describes how it computes the times.

`void psion_game_time_per_move(struct psion_engine *eng, uint32_t ms)`
: Psion decides, with its own schedule over the game, for an average
  of `ms` a move: 20 moves in 20 times that, then 10 moves in 10 times,
  each move's target and limit from the time left to the control. It's
  the schedule of Psion's levels 1 to 12, computed in ms and 32 bits
  instead of Psion's seconds and 16 bits. The UCI program doesn't use
  it; it's for experiments with Psion's own time management.

`void psion_game_time_ponderhit(struct psion_engine *eng, uint32_t target, uint32_t limit, uint32_t spent)`
: At a ponderhit, with the caller's times: the times for the move now,
  the time already spent pondering, and the search's clock starting
  again without a cap.

`void psion_game_clock(struct psion_engine *eng, uint32_t ms)`
: During a search: `ms` more of the search's time. Psion's timer
  interrupt counted its seconds; here the caller adds the time passed
  since its last call, usually from `poll`.

## Callbacks

### The host

```c
struct psion_host {
    void (*poll)(void *ctx);
    void (*make)(void *ctx, uint16_t move);
    void (*move)(void *ctx, const struct psion_move *move);
    void (*notice)(void *ctx, const char *what);
    void (*fault)(void *ctx, const char *what);
};
void psion_set_host(struct psion_engine *eng, const struct psion_host *host, void *ctx);
```

Each callback gets the `ctx` given to `psion_set_host()`, so several
engines in one program can be told apart. A member left `NULL` isn't
called, and a new engine has none. The engine keeps the pointer, not a
copy, so the struct must stay valid while the engine uses it. The same
goes for `psion_set_reports()`.

`poll`
: Called regularly during a search, where Psion read its keyboard, and
  at least once an iteration ([bugs.md](bugs.md), bug 5). Here the
  caller reads its input, feeds the
  clock (`psion_game_clock()`) and stops the search if it must
  (`psion_game_move_now()`).

`make`
: Called for each move made, in the search or the game, with Psion's
  word for the move: the from-square in the high byte and the to-square
  in the low byte, as offsets on its board (a8 = 00h, h1 = EEh), with
  flags in bits 0 and 4 of each. It's for counting and tracing;
  decoding it needs the position, which only the engine has. A caller
  can check a node limit here, to stop a search exactly at it. Keep it
  quick: it's called millions of times a second.

`move`
: Called for each move played in the game, the caller's or the
  engine's.

`notice`
: Called when the engine met a case Lang's code doesn't handle and went
  on in a way of its own (such as a king captured deep in a search),
  for the caller to report.

`fault`
: Called when an internal check fails: the engine has met a case it
  can't go on from, where Lang's code would go astray (a list or an
  address outside its data, or a case it doesn't handle). Like a failed
  `assert()`, a fault means a bug in the engine, never a mistake of the
  caller's. Wrong input is returned as a result instead: an illegal
  move or set-up, for example. No fault has been seen in play since
  v4.1; if one occurs, please report it with its message.

  It must not return. The caller either ends the program (the UCI
  program prints the message and exits) or leaves with `longjmp()` to
  code that then only frees that engine; other engines go on. Without
  a `fault` callback, or if it returns, the engine calls `abort()`.

None of the callbacks may call into the engine other than
`psion_game_move_now()`, `psion_game_clock()` and the functions that
read its state (below).

### The reports

```c
struct psion_reports {
    void (*iteration)(void *ctx, uint8_t step, uint16_t low, uint16_t high);
    void (*root_move)(void *ctx);
    void (*line)(void *ctx, uint16_t score, const struct psion_move *moves, int n);
    void (*fail_low)(void *ctx, uint16_t low);
    void (*fail_high)(void *ctx, uint16_t high, const struct psion_move *move);
};
void psion_set_reports(struct psion_engine *eng, const struct psion_reports *reports, void *ctx);
```

What the search reports as it goes, each with the `ctx` given to
`psion_set_reports()`. A member left `NULL` isn't called, and `reports = NULL`
turns the reports off.

`iteration`
: An iteration begins: its step (`psion_game_iteration()`), and the
  window of its scores.

`root_move`
: The search of a root move begins.

`line`
: A new best line at the root: its score and its `n` moves, at most
  `PSION_LINE_MAX` (20); when in strict mode, 8 at most. The engine decodes
  them by following the line from the root. The line is legal from the
  root position.

`fail_low`, `fail_high`
: No root move got above the window's lower end, or this move
  (`fail_high`'s `move`) reached its upper end. The iteration is searched again without that end.

### The search's state

These may be called at any time, also from the callbacks.

`uint8_t psion_game_iteration(struct psion_engine *eng)`
: The iteration's step, as Psion counts its depth.

`unsigned psion_game_deepest(struct psion_engine *eng)`
: The deepest ply this search has reached.

`unsigned long long psion_game_nodes(struct psion_engine *eng)`
: The moves made since the engine was made, counting only the moves
  that are legal. For a search's nodes, take the difference from its
  start.

`unsigned long long psion_board_zero_writes(struct psion_engine *eng)`
: Psion's own node count, as psion-uci measured it: the writes of 0
  to the board, two per node. Used with `--strict`.

## The book

`int psion_book_walk(int (*visit)(const struct psion_move *path, int n, int subtree, void *ctx), void *ctx)`
: Goes through every entry of the opening book, depth first, without an
  engine. For each, `visit()` gets the moves from the start position
  to it, its own the last (`n` of them, at most
  `PSION_BOOK_DEPTH_MAX`), and whether it has moves after it. The walk
  stops when `visit()` returns non-zero, and returns that. The UCI
  program uses it to find whether a FEN is a book position, so that
  it can set it up as the book's moves to it.
