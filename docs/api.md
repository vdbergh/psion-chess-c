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
  A search may stop by itself or it may be stopped
  by the caller from a callback. 
- **The engine is completely deterministic.** It has no clock and no
  randomness of its own. The caller tells it how much time has passed
  via `psion_game_clock()`, typically from the `poll` callback, and it passes
  the random number  used for selecting book moves via `psion_game_set_random()`.
  Thus, given the same sequence of calls, an engine
  searches exactly the same way.
- **Error handling.** Illegal arguments are handled gracefully by the api.
  If the engine
  crashes, freezes or invokes the `fault` callback (a failed assertion) then that is considered to
  be an engine bug.
  In strict mode, recovery from a bug in Lang's code that would cause a crash, freeze or corrupted data
  triggers a `notice` callback with a diagnostic message.

A typical search:

```c
struct psion_engine *eng = psion_engine_new();
psion_game_set_strict(eng, 0);
psion_set_host(eng, &host, ctx);           /* the callbacks */

psion_game_set_position(eng, setup, moves, n);
psion_game_time_infinite(eng);             /* the caller stops it */
psion_game_clear_killers(eng);             /* a search on its own */
psion_game_set_random(eng, r);
struct psion_think result;
psion_game_think(eng, &result);            /* the callbacks run in here */
```

## Encodings

**Squares** Throughout a square with file `f` (0 = a) and rank `r` (0 = rank 1) is
encoded as `(7 - r) * 8 + f`. Thus a8 = 0, b8 = 1, …, h8 = 7, a7 = 8, …, h1 = 63.

**Moves** Throughout moves are represented by the struct
`psion_move`:

```c
struct psion_move {
    uint8_t from, to;      /* square numbers */
    uint8_t promotion;     /* 'Q', 'R', 'B', 'N', or 0 */
};
```
where castling is represented by the king's move (like e1g1).
The only exception is the `move`  argument for the `make` callback which uses
Psion's internal 16-bit encoding. Decoding
millions of moves a second would slow the search too much.

The absence of a move is encoded as `PSION_MOVE_NONE` (`{0, 0, 0}`) and
`PSION_MOVE_IS_NONE(m)` tests for it.

**Scores** in the reports are for the side to move. To obtain
the centipawn score use `((int)score - 0x8000) * 100 / 24`.

## Creating an engine

`struct psion_engine *psion_engine_new(void)`
: Creates the engine and sets up the start position. Returns `NULL` if the memory
  allocation fails.

`void psion_engine_free(struct psion_engine *eng)`
: Frees the engine.

`void psion_game_set_strict(struct psion_engine *eng, int strict)`
: In strict mode (`strict != 0`) the engine behaves almost
  exactly like Psion 2.13. Only three very rare issues with Psion's search
  that could lead to an engine crash or freeze have been fixed. In non-strict mode
  (`strict == 0`) some further small bugs and quirks in the interaction
  of Psion's search with its environment have also been fixed. See
  [Changes](../README.md#Changes).
  
## Setting up a position

A position is represented by the following struct:

```c
struct psion_setup {
    char piece[64];      /* a FEN letter per square number, 0 for empty */
    int white;           /* 1: White to move */
    unsigned castling;   /* PSION_CASTLE_WK | _WQ | _BK | _BQ */
    int ep;              /* the en passant square (square number), -1 for none */
    int plies;           /* the number of plies played so far, -1 if not known */
    int halfmoves;       /* the halfmove clock, 0 if not known */
};
```

`int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup, const struct psion_move *moves, int n)`
: Sets up a position (or the start position if `setup == NULL`) and plays `n` moves from the given list.
  Returns -1 when Psion rejects the position and
  otherwise returns the number of moves played.  This may be fewer than `n` if an illegal move
  is encountered or if a position
  is encountered in strict mode which Psion considers to be drawn. 
  Invalid castling or en passant rights are silently corrected
  but otherwise invalid input is rejected.
  
  When in strict mode, the engine also does  after each move  what Psion does at
  the start of the user's turn: it scores the legal moves and asks the
  book for a hint. This changes the killer moves and the random state.

`void psion_game_get_position(struct psion_engine *eng, struct psion_setup *position)`
: Returns the current position.

`void psion_game_new(struct psion_engine *eng)`
: A new game from the start position: a shorthand for
  `psion_game_set_position(eng, NULL, NULL, 0)`.

`int psion_game_play(struct psion_engine *eng, const struct psion_move *move)`
: Plays a move in the game. Returns 0 on success and -1 if the move is illegal.
 If Psion's own time management is used (the "levels", implemented in the api as `psion_game_time_per_move()`)
 then the time spent on a move played
  right after `psion_game_think()` is charged to Psion. Any other move
  is charged to the user.


`enum psion_game_status psion_game_status(struct psion_engine *eng)`
: Returns the current game state. Possible values are
   `PSION_GAME_ON`, `PSION_GAME_CHECKMATE`, `PSION_GAME_STALEMATE`,
   `PSION_GAME_REPETITION`, `PSION_GAME_FIFTY`, `PSION_GAME_MATERIAL`.
   Here `PSION_GAME_ON = 0` and the other states are powers of two
   so they can be tested with a mask. To check if a game is drawn use `status & PSION_GAME_DRAW`.
  Note that in strict mode draw detection is buggy: 3-fold repetition
  detection does not take castling or en passant rights into account;
  the halfmove counter is reset after castling (which is against the rules) and a draw by insufficient
  material is not recognized. So in strict mode it is recommended that the caller
  handles draw detection itself.

## Searching

The result of a search is represented by the following struct:

  ```c
  struct psion_think {
      struct psion_move move;    /* PSION_MOVE_NONE if none */
      struct psion_move ponder;  /* the reply expected, or PSION_MOVE_NONE */
      enum psion_search_end end; /* how did the search end? */
  };
  ```

  The possible values for `end` are:
  
  - `PSION_END_BOOK`: the move comes from the book.
  - `PSION_END_STOPPED`: the caller stopped the search using `psion_game_move_now()`.
  - `PSION_END_TIME`: Psion's own time management ended the search.
  - `PSION_END_COMPLETE`: the entire tree (bounded by Psion's built in depth limit) was searched.
    In strict mode at level Infinite (implemented in the api as `psion_game_time_infinite()`), the engine never returns `PSION_END_COMPLETE` but
    repeats the last iteration over and over again. It is the responsibility of the caller to stop it.
  - `PSION_END_GAME_OVER`: no search: the position is mate or stalemate or, in strict mode, Psion thinks the
    position is a 3-fold repetition or a fifty moves draw. Use `psion_game_status()` to
    get the actual result.



`void psion_game_think(struct psion_engine *eng, struct psion_think *result)`
: Searches the position and returns the result, without playing the move found, if any.
  When not in strict mode, a drawn position, which is not stalemate, is searched like any other
  position but in strict mode the engine returns `PSION_MOVE_NONE` with `PSION_END_GAME_OVER` when Psion thinks the position is a draw.

`void psion_game_move_now(struct psion_engine *eng)`
: Stops the search: should be called from one of the callbacks `poll` or `make`.

`int psion_game_search_moves(struct psion_engine *eng, const struct psion_move *moves, int n)`
: Instructs future searches on the current position to search the first `n` moves from the given list,
  and to ignore the book. Returns -1 if one of the first `n`
  entries from the list is illegal or if `n < 0` or `n > PSION_SEARCH_MOVES_MAX` (256), in which case nothing changes. Returns 0 otherwise. `psion_game_search_moves(eng, NULL, 0)` reverts the effect of this call.

`void psion_game_set_book(struct psion_engine *eng, int on)`
: `on == 1` enables the book; `on == 0` disables it.

### A search on its own

In strict mode Psion carries its killer moves and updates its random number from one search to
the next, so a search depends on all those before it. In non-strict mode, searches
in the same position return identical results.

The following
functions make it possible to interact with Psion's state.

`void psion_game_clear_killers(struct psion_engine *eng)`
: Clears the killer moves. This is only useful in strict mode.
  In non-strict mode `psion_game_think()` clears the killers itself.

`void psion_game_set_random(struct psion_engine *eng, uint16_t n)`
: Provides the engine with a number, typically randomly chosen, which is used to select book moves.
  In non-strict mode this number is kept constant across api calls so that
  searches in the same position return identical book moves. In strict mode
  the number is updated internally by Psion.

## Time

The engine does not measure time itself: the caller feeds it the time
with `psion_game_clock()` typically from the `poll` callback.
By convention we think of time as being expressed in wall clock
milliseconds, but this is only a convention. Any unit can be used.

The engine has four time management modes which may be selected
using one of the following api calls:

`void psion_game_time_infinite(struct psion_engine *eng)`
:  the search runs until the caller calls
  `psion_game_move_now()` or until it is complete (`end == PSION_END_COMPLETE`).

`void psion_game_time_given(struct psion_engine *eng, uint32_t target, uint32_t limit, uint32_t cap)`
: Psion uses its own time management  to decide																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																																						when to stop the search, taking into account the caller provided a target
  and limit times.


Psion decides, with the caller's times, in ms: the time to aim for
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

`void psion_game_time_beginner(struct psion_engine *eng)`
: Psion's level 0, its weakest: one iteration at the shallowest step,
  then a move chosen at random among the best, by the number set with
  `psion_game_set_random()`. The search ends with `PSION_END_TIME`. The
  UCI program doesn't use it.

`void psion_game_time_ponderhit(struct psion_engine *eng, uint32_t target, uint32_t limit, uint32_t spent)`
: At a ponderhit, with the caller's times: the times for the move now,
  the time already spent pondering, and the search's clock starting
  again without a cap.

`void psion_game_clock(struct psion_engine *eng, uint32_t now)`
: The caller's time now, in ms, from a monotonic clock (32 bits, so it
  may wrap), usually from `poll`. The engine counts the time passed
  since the last call: none at the first call, nor if the time went
  back. During a search it is the search's time; otherwise it is the
  time waited for the user's move, and in strict mode Psion counts its
  random number up while it waits. `psion_game_think()` polls once before
  its search starts, so a wait is counted there.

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
