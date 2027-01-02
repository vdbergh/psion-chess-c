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
  and initialized via `psion_engine_new()`. Every api call takes an engine
  as its first argument. The api has no mutable global data so a program
  can use any number of engines at the same time.
- **Api calls are synchronous.** No api call waits for input or starts a
  thread. While searching, the engine communicates with the caller through
  callbacks, executed in the same thread. A search may stop by itself or
  it may be stopped by the caller from a callback.
- **The engine is completely deterministic.** It has no clock and no
  randomness of its own. The caller gives it the time through the `time`
  callback, and it passes the random number used for selecting book moves
  via `psion_game_set_random()`. Thus, given the same sequence of calls,
  an engine searches exactly the same way.
- **Error handling.** Illegal arguments are handled gracefully by the api.
  If the engine crashes, freezes or invokes the `fault` callback (a failed
  assertion) then that is considered to be an engine bug. In strict mode,
  recovery from a bug in Lang's code that would cause a crash, freeze or
  corrupted data triggers a `notice` callback with a diagnostic message.

A typical search:

```c
struct psion_engine *eng = psion_engine_new(ctx);
psion_engine_callbacks(eng)->poll = on_poll;  /* the callbacks used */
psion_engine_callbacks(eng)->line = on_line;
psion_game_set_position(eng, setup);
for (int i = 0; i < n; i++)
    psion_game_play(eng, &moves[i]);
psion_game_time_infinite(eng);             /* the caller stops it */
psion_game_set_random(eng, r);
struct psion_think result;
psion_game_think(eng, &result);            /* the callbacks run in here */
```

## Encodings and conventions

**Squares** Throughout a square with file `f` (0 = a) and rank `r` (0 =
rank 1) is encoded as `(7 - r) * 8 + f`. Thus a8 = 0, b8 = 1, …, h8 = 7,
a7 = 8, …, h1 = 63.

**Moves** Throughout moves are represented by the struct `psion_move`:

```c
struct psion_move {
    uint8_t from, to;      /* square numbers */
    uint8_t promotion;     /* 'Q', 'R', 'B', 'N', or 0 */
};
```
where castling is represented by the king's move (like e1g1). The only
exception is the `move` argument for the `make` callback which uses
Psion's internal 16-bit encoding. Decoding millions of moves a second
would slow the search too much.

The absence of a move is encoded as `PSION_MOVE_NONE` (`{0, 0, 0}`) and
`PSION_MOVE_IS_NONE(m)` tests for it.

**Scores** in the reports are for the side to move. To obtain the
centipawn score use `((int)score - 0x8000) * 100 / 24`.

**Times** are expressed in `psion_ms` (`uint32_t`). By convention we think
of time as being expressed in wall clock milliseconds but any unit can be
used.

## Creating an engine

`struct psion_engine *psion_engine_new(void *ctx)`
: Creates the engine and sets up the start position. The pointer `ctx`
  (opaque to the engine) is passed to every callback, so that the caller
  can preserve state across them; it may be `NULL`. Returns `NULL` if the
  memory allocation fails.

`void psion_engine_free(struct psion_engine *eng)`
: Frees the engine.

`void psion_game_set_strict(struct psion_engine *eng, int strict)`
: In strict mode (`strict != 0`) the engine behaves almost exactly like
  Psion 2.13. Only three very rare issues with Psion's search that could
  lead to an engine crash or freeze have been fixed. In default mode
  (`strict == 0`, a new engine's) some further small bugs and quirks in
  the interaction of Psion's search with its environment have also been
  fixed. See [Changes](../README.md#changes).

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

`int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup)`
: Sets up a position (or the start position if `setup == NULL`). Returns
  0 on success and -1 when Psion rejects the position. Invalid castling
  or en passant rights are silently corrected but otherwise invalid input
  is rejected.

  When in strict mode, the engine also does after the set-up what Psion
  does at the start of the user's turn: it scores the legal moves and asks
  the book for a hint. This changes the killer moves and the random state.

`void psion_game_get_position(struct psion_engine *eng, struct psion_setup *position)`
: Returns the current position.

`void psion_game_new(struct psion_engine *eng)`
: A new game from the start position: a shorthand for
  `psion_game_set_position(eng, NULL)`.

`int psion_game_play(struct psion_engine *eng, const struct psion_move *move)`
: Plays a move in the game. Returns 0 on success and -1 if the move is
  illegal or, in strict mode, if Psion considers the game drawn. In strict
  mode, after each move the engine also does what Psion does at the start
  of the user's turn (see `psion_game_set_position()`). If Psion's own time management is used (the levels 1-12,
  implemented in the api as `psion_game_time_per_move()`) then the time
  spent on a move played right after `psion_game_think()` is charged to
  Psion. Any other move is charged to the user.

`enum psion_game_status psion_game_status(struct psion_engine *eng)`
: Returns the current game state. Possible values are `PSION_GAME_ON`,
  `PSION_GAME_CHECKMATE`, `PSION_GAME_STALEMATE`, `PSION_GAME_REPETITION`,
  `PSION_GAME_FIFTY`, `PSION_GAME_MATERIAL`. Here `PSION_GAME_ON = 0` and
  the other states are powers of two so they can be tested with a mask. To
  check if a game is drawn use `status & PSION_GAME_DRAW`. Note that in
  strict mode draw detection is buggy: 3-fold repetition detection does
  not take castling or en passant rights into account; the halfmove
  counter is reset after castling (which is against the rules) and a draw
  by insufficient material is not recognized. So in strict mode it is
  recommended that the caller handles draw detection itself.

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
- `PSION_END_STOPPED`: the caller stopped the search using
  `psion_game_stop_think()`.
- `PSION_END_TIME`: Psion's own time management ended the search.
- `PSION_END_COMPLETE`: the entire tree (bounded by Psion's built in depth
  limit) was searched. In strict mode at level Infinite (implemented in
  the api as `psion_game_time_infinite()`), the engine never returns
  `PSION_END_COMPLETE` but repeats the last iteration over and over again.
  It is the responsibility of the caller to stop it.
- `PSION_END_GAME_OVER`: no search: the position is mate or stalemate or,
  in strict mode, Psion thinks the position is a 3-fold repetition or a
  fifty moves draw. Use `psion_game_status()` to get the actual result.

`void psion_game_think(struct psion_engine *eng, struct psion_think *result)`
: Searches the position and returns the result, without playing the move
  found, if any. In default mode, a drawn position, which is not
  stalemate, is searched like any other position but in strict mode the
  engine returns `PSION_MOVE_NONE` with `PSION_END_GAME_OVER` when Psion
  thinks the position is a draw.

`void psion_game_stop_think(struct psion_engine *eng)`
: Stops the search: should be called from one of the callbacks `poll` or
  `make`. This corresponds to the user pressing "M" (move now) in Psion's
  graphical interface, except that no move is being made.

`void psion_game_time_ponderhit(struct psion_engine *eng)`
: Ends the pondering of a search started with `psion_game_time_ponder()`:
  should be called from the `poll` callback.

`int psion_game_search_moves(struct psion_engine *eng, const struct psion_move *moves, int n)`
: Instructs future searches on the current position to search the first
  `n` moves from the given list, and to ignore the book. Returns -1 if one
  of the first `n` entries from the list is illegal or if `n < 0` or
  `n > PSION_SEARCH_MOVES_MAX` (256), in which case nothing changes.
  Returns 0 otherwise. `psion_game_search_moves(eng, NULL, 0)` reverts the
  effect of this call.

`void psion_game_set_book(struct psion_engine *eng, int on)`
: `on == 1` enables the book; `on == 0` disables it.

### Independent searches

In strict mode Psion carries its killer moves and updates its random
number from one search to the next, so a search depends on all those
before it. In default mode, searches in the same position return
identical results.

The following functions make it possible to interact with Psion's state.

`void psion_game_clear_killers(struct psion_engine *eng)`
: Clears the killer moves. This is only useful in strict mode. In the
  default mode `psion_game_think()` clears the killers itself.

`void psion_game_set_random(struct psion_engine *eng, uint16_t n)`
: Provides the engine with a number, typically randomly chosen, which is
  used to select book moves (and the random move when
  `psion_game_time_beginner()` is used). In default mode this number
  is kept constant across api calls so that searches in the same position
  return identical moves. In strict mode the number is updated internally
  by Psion.

## Time

The engine does not measure time itself but receives the time from the
caller through the `time` callback. There are five time management modes.
The first three correspond to Psion's "levels".

`void psion_game_time_infinite(struct psion_engine *eng)`
: A search runs until the caller calls `psion_game_stop_think()` or
  until it is complete (`end == PSION_END_COMPLETE`). This corresponds to
  Psion's level 13.

`void psion_game_time_per_move(struct psion_engine *eng, psion_ms target)`
: Psion uses its own time management (as used in its levels 1-12) for the
  whole game and tries to make the average time per move equal to the
  target.

`void psion_game_time_beginner(struct psion_engine *eng)`
: a search executes a single iteration and then chooses a random move
  among the best moves. The search ends with `PSION_END_TIME`. This is
  Psion's level 0.

Since Psion's time management is not flexible enough to cover the full
range of UCI time controls, the next two modes specialize Psion's time
management to a single search.

`void psion_game_time_given(struct psion_engine *eng, psion_ms target, psion_ms limit)`
: Psion decides when to stop a search using its own time management,
  taking into account the target and limit times the caller provides.

`void psion_game_time_ponder(struct psion_engine *eng, psion_ms target, psion_ms limit)`
: Like `psion_game_time_given()` but a search does not stop by time until
  the caller calls `psion_game_time_ponderhit()`.

## Callbacks

The engine's collection of callbacks is given by the following struct.

```c
struct psion_callbacks {
    /* the host */
    void (*poll)(void *ctx);
    void (*make)(void *ctx, uint16_t move);
    void (*notice)(void *ctx, const char *what);
    void (*fault)(void *ctx, const char *what);
    psion_ms (*time)(void *ctx);
    /* the reports */
    void (*iteration)(void *ctx, uint8_t step, uint16_t low, uint16_t high);
    void (*root_move)(void *ctx, const struct psion_move *move);
    void (*line)(void *ctx, uint16_t score, const struct psion_move *moves, int n);
    void (*fail_low)(void *ctx, uint16_t low);
    void (*fail_high)(void *ctx, uint16_t high, const struct psion_move *move);
};
```

A NULL field means that the callback is not implemented.
Each callback is called with the `ctx` argument given to `psion_engine_new()`.
The callbacks may
only call `psion_game_stop_think()`, `psion_game_time_ponderhit()` and the
functions that read the engine's state (see below).
A freshly created engine implements no callbacks.



`struct psion_callbacks *psion_engine_callbacks(struct psion_engine *eng)`
: Returns the engine's collection of callbacks.

`void psion_engine_callbacks_reset(struct psion_engine *eng)`
: Sets all the callbacks back to NULL, as in a freshly created engine.
  The `ctx` given to `psion_engine_new()` is kept.



### The host

`poll`
: Called regularly during a search and at least once per iteration. It is
  an opportunity for the caller to inspect its input stream and to
  possibly call `psion_game_stop_think()` or
  `psion_game_time_ponderhit()`. Corresponds to Psion reading its
  keyboard.

`make`
: Called for each move made during search, using Psion's internal encoding
  for the move (see [engine.md](engine.md#psions-move-words)). A caller
  could for example check a node limit here to possibly stop a search.
  Keep it quick: it's called millions of times a second.

`notice`
: Called in strict mode after recovery from a bug in Lang's code that
  would cause a crash, freeze or corrupted data. The argument is a
  diagnostic message.

`fault`
: Called when an internal check fails: a fault always means a bug in the
  engine, never a mistake of the caller. Please report it with its message
  if you ever encounter one.

  The `fault` callback is not meant to return like a normal function. The
  caller should either abort the whole program or use `longjmp()` to
  return to a place where the engine can be safely freed. If the `fault`
  callback is not implemented or if it returns anyway, the engine calls
  `abort()`.

`time`
: Returns the caller's time from a monotonic clock in `psion_ms` (32 bits,
  so it may wrap). A `time` callback that is not implemented is pretended
  to always return 0. This is not an error but usually nonsensical
  except when `psion_game_time_infinite()` or `psion_game_time_beginner()`
  are in effect.

### The reports

Callbacks triggered by events during the search.

`iteration`
: The start of an iteration with its score window.

`root_move`
: A new root move is searched. Root moves whose result is only evaluated
  and not searched further aren't reported. This occurs very often during
  the first few iterations.

`line`
: A new best line at the root with its score and PV (length `n` moves). In
  strict mode `n <= 8`. The line is always legal.

`fail_low`, `fail_high`
: An iteration failed low or high. In the latter case the move failing
  high is also reported.

### The search's state

The following functions may be called at any time, also from the
callbacks.

`uint8_t psion_game_iteration(struct psion_engine *eng)`
: The iteration's step. Convert to depth via (step + 1) / 2. Note that as
  the [Limitations](../README.md#limitations) section of the README.md
  points out, this is slightly incorrect.

`unsigned psion_game_deepest(struct psion_engine *eng)`
: The deepest ply reached by this search.

`unsigned long long psion_game_nodes(struct psion_engine *eng)`
: The current node count (the number of legal moves made) in this or the
  latest search.

`unsigned long long psion_board_zero_writes(struct psion_engine *eng)`
: A legacy function. The number of zero writes to the board since the
  engine was created. Halving this number gives an approximation for the
  (cumulative) node count. This is how psion-uci counted nodes. This
  function is used in the UCI adapter when started with `--strict`.

## The book

`int psion_book_moves(const struct psion_move *path, int n, struct psion_move moves[PSION_BOOK_MOVES_MAX])`
: Returns the opening book's moves after the sequence of moves
  `path[0..n-1]` from the start position into the array `moves`. Returns
  the number of book moves or -1 if the line isn't in the book. Used by
  the UCI adapter to verify if a FEN is in the book.
