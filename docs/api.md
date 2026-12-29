# The engine's interface

This is a reference for programs that use the Psion engine
(`psion_engine/`, built as `libpsionengine.a`) through its interface,
`psion_engine/psion_engine.h`. The UCI program in `adapter/` is one such
program. [engine.md](engine.md) explains how the engine works inside;
this document only says how to use it.

A complete example is [`tests/unit/example.c`](../tests/unit/example.c).
`make check` builds and runs it.

## Overview

- **An engine** is a `struct psion_engine`, opaque to the caller, made
  by `psion_engine_new()`. Every call takes it as its first argument.
  The engine has no global data that changes, so a program can use any
  number of engines, also on different threads.
- **Calls are synchronous.** No call waits for input or starts a
  thread. `psion_game_think()` searches until the search ends or the
  caller stops it, and returns. While it searches, the engine calls the
  caller's callbacks, on the same thread, from inside the call.
- **The engine is completely deterministic.** It has no clock and no
  randomness of its own. The caller tells it how much time has passed
  (`psion_game_clock()`, typically from the `poll` callback) and sets
  its random number
  (`psion_game_set_random()`), which decides the book's choice. Given
  the same calls in the same order, an engine searches the same way.
  The caller may stop searches with `psion_game_move_now()`, also from
  a callback.
- **The caller keeps the game.** The engine plays the moves it is
  given, but it doesn't decide when a game is over by mate, stalemate
  or the rules of draws. The caller does. It also keeps the position
  itself, to turn the engine's moves into notation.
- **One function must be defined** by the program: `psion_fault()`,
  called when the engine meets a case it can't go on from.

A typical search:

```c
struct psion_engine *eng = psion_engine_new();
psion_game_start(eng);
psion_game_set_strict(eng, 0);
psion_set_host(eng, &host, ctx);           /* the callbacks */

psion_game_set_position(eng, setup, moves, n);
psion_game_set_level(eng, 0x0D);           /* Infinite: the caller stops it */
psion_game_give_times(eng, 0, 0, PSION_NO_CAP);
psion_game_clear_killers(eng);             /* a search on its own */
psion_game_set_random(eng, r);
uint16_t move;
int result = psion_game_think(eng, &move);  /* the callbacks run in here */
```

## Squares and moves

The interface uses two numberings of the squares.

- **Square numbers**, in `struct psion_move` and `struct psion_setup`:
  0 = a8, 1 = b8, …, 7 = h8, 8 = a7, …, 63 = h1. For a file `f` (0 =
  a) and a rank `r` (0 = rank 1) that is `(7 - r) * 8 + f`.
- **Move words**, the 16-bit moves the engine gives (`uint16_t`): the
  from-square in the high byte, the to-square in the low byte, each as
  an offset on the engine's board: `(7 - r) * 32 + f * 2`, so a8 = 00h
  and h1 = EEh. Bits 0 and 4 of each byte are flags. Mask them off with
  `& 0xEE` to get the square.

A move given to the engine:

```c
struct psion_move {
    uint8_t from, to;      /* square numbers */
    uint8_t promotion;     /* 'Q', 'R', 'B', 'N', or 0 */
};
```

**A promotion in a move word:** bits 0 and 4 of the from-square's byte
give the new piece: none = queen, bit 0 = rook, bit 4 = bishop, both =
knight. The word doesn't say that it is a promotion. Whether it is, the
position tells: a pawn moving to the last rank. In C:

```c
uint8_t from = m >> 8;
char piece = "qrbn"[(from & 1) | ((from >> 3) & 2)];
```

**The position:** `psion_game_get_position()` (below) gives the game's
position, so a move word can be decoded against it. During a search the
engine's board holds the search's position, so the callbacks shouldn't
read it to decode moves. Decode against a position you keep yourself.

**Scores**, in the reports, are for the side to move, 24 to a pawn,
biased by 8000h: in centipawns, `((int)score - 0x8000) * 100 / 24`.

## Making an engine

`struct psion_engine *psion_engine_new(void)`
: Makes an engine, with the data of Psion's program as it starts, or
  returns 0 if there's no memory. Nothing else is needed: the engine's
  constant data is compiled in.

`void psion_engine_free(struct psion_engine *eng)`
: Frees an engine. Don't call it during a search, that is, from a
  callback.

`void psion_game_start(struct psion_engine *eng)`
: Must be called once, first: sets up the board and a new game, at
  level 3.

`void psion_game_set_strict(struct psion_engine *eng, int strict)`
: Strict (the default for a new engine): Psion 2.13 as it was, with
  lines of 8 moves at most and none of the fixes of
  [bugs.md](bugs.md) that change a search. This mode exists to compare
  with psion-uci. Not strict (`strict = 0`): lines to the deepest ply,
  the fixes, and a FEN's move number used ([strict-mode.md](strict-mode.md)).
  Most programs should set it to 0, once, after `psion_game_start()`.

## Setting up the game

`int psion_game_set_position(struct psion_engine *eng, const struct psion_setup *setup, const struct psion_move *moves, int n)`
: Sets the game from scratch: a new game, the position `setup` (or the
  start position if `setup` is 0), then the `n` moves played. Returns
  the number of moves played. That's fewer than `n` if a move isn't legal or
  the game is drawn as Psion counts it, and -1 if Psion doesn't take the
  position.

  When strict, after each step the engine also does what Psion did at
  the start of the user's turn: it scores the legal moves and asks the
  book for a hint. This changes the killer moves and the random number,
  as in psion-uci. Not strict, it doesn't.

```c
struct psion_setup {
    char piece[64];      /* a FEN letter per square number, 0 for empty */
    int white;           /* 1: White to move */
    unsigned castling;   /* PSION_CASTLE_WK | _WQ | _BK | _BQ */
    int ep;              /* the en passant square (square number), -1 for none */
    int plies;           /* the game's plies before it, -1 if not known */
};
```

  The fields are those of a FEN, but for the halfmove clock, which the
  engine doesn't use:

  - `castling`: the rights, `PSION_CASTLE_WK` and `PSION_CASTLE_WQ` for
    White's castling short and long, `PSION_CASTLE_BK` and
    `PSION_CASTLE_BQ` for Black's. A right whose king and rook aren't on
    their squares is ignored.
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
    say "1". Not strict, the evaluation's opening term counts from it.
    Psion's set-up mode took every position as at move 11.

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

  Call it between searches. During a search it gives the search's
  position.

`void psion_game_new(struct psion_engine *eng)`
: A new game from the start position, as Psion starts one, without the
  user's turn that `psion_game_set_position()` has when strict.

`int psion_game_play(struct psion_engine *eng, const struct psion_move *move)`
: Plays a move in the game. Returns 0 if it isn't legal.

`void psion_game_play_found(struct psion_engine *eng)`
: Plays the move the last `psion_game_think()` found. With
  `psion_game_play()`, for a program that plays a game on from move to
  move instead of setting the position before each search. The UCI
  program does the latter.

`int psion_game_drawn(struct psion_engine *eng)`
: Whether the last move played made a draw by repetition or the 50
  moves, as Psion counts them. Only when strict. Psion's repetition
  test ignores castling and en passant rights ([bugs.md](bugs.md),
  bug 1), so not strict, the caller decides draws by the rules itself.
  Mates and stalemates are always the caller's to see.

## Searching

`int psion_game_think(struct psion_engine *eng, uint16_t *move)`
: Searches the game's position for the side to move, and gives the
  move found in `*move` (a move word), without playing it. Returns 1
  with a move, 0 if the search found none, or -1 if the game is drawn
  as Psion counts it (then Psion doesn't search). From the book, the
  move comes at once. After the search the board holds the game's
  position again.

`enum psion_search_end psion_game_search_end(struct psion_engine *eng)`
: Why the last `psion_game_think()` ended:
  - `PSION_END_BOOK`: the move is the book's.
  - `PSION_END_STOPPED`: the caller stopped it (`psion_game_move_now()`).
  - `PSION_END_TIME`: Psion's own time management ended it.
  - `PSION_END_COMPLETE`: it searched all it can. Either an iteration
    searched nothing below the root (every root move repeats a
    position), or the deepest step, 1Bh, is done. Not in strict mode,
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

`int psion_game_book_reply(struct psion_engine *eng, uint16_t *move)`
: When the move found was the book's: plays it, and gives the book's
  reply to it in `*move`, a move to ponder on. Returns 0 if the move
  wasn't the book's or the book has no reply. The game is then a move
  on, and the random number drawn on: set the position again before
  the next search.

`void psion_game_search_moves(struct psion_engine *eng, const struct psion_move *moves, int n)`
: The moves the next searches choose among (UCI's `go searchmoves`):
  `n` legal moves, at most `PSION_SEARCH_MOVES_MAX` (256). `n = 0` for
  all moves, the default. With moves given, the book isn't asked.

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
  a key. For strict mode.

## Time

The engine measures nothing itself. The caller has two ways to end a
search:

- **The caller decides:** level Infinite (`psion_game_set_level(eng,
  0x0D)`) and `psion_game_give_times(eng, 0, 0, PSION_NO_CAP)`. The
  search runs until the caller calls `psion_game_move_now()`, for a
  fixed time, depth or number of nodes. This is how the UCI program
  runs `go movetime`, `depth`, `nodes` and `infinite`.
- **Psion decides**, with its own time management: level 11
  (`psion_game_set_level(eng, 0x0B)`), the times given with
  `psion_game_give_times()`, and the time passed fed with
  `psion_game_clock()` from the `poll` callback. Psion then decides
  between iterations whether to go on, and stops at the limit. This is
  how the UCI program plays with a clock. [uci.md](uci.md) describes
  how it computes the times.

`void psion_game_give_times(struct psion_engine *eng, uint32_t target, uint32_t limit, uint32_t cap)`
: The times of the searches to come, in ms: the time to aim for and the
  most to use. `target = 0` lets Psion compute them from its level.
  The search's time counts up to `cap` at most (`PSION_NO_CAP`: no
  cap). A cap is for pondering: the time thought on the opponent's
  clock counts only so far, until `psion_game_set_times()`.

`void psion_game_set_times(struct psion_engine *eng, uint32_t target, uint32_t limit, uint32_t spent)`
: At a ponderhit, with Psion's own time management: the times for the
  move now, the time already spent pondering, and the search's clock
  starting again without a cap.

`void psion_game_clock(struct psion_engine *eng, uint32_t ms)`
: During a search: `ms` more of the search's time. Psion's timer
  interrupt counted its seconds; here the caller adds the time passed
  since its last call, usually from `poll`.

`void psion_game_set_level(struct psion_engine *eng, uint8_t level)`
: Psion's level: 0 to 0Dh (0Bh level 11, 0Dh Infinite), or 80h and up
  for a level of its own (one iteration of the step the level gives).
  The UCI program uses only 11 and Infinite. The levels' own times per
  move still run 300 times too fast, and a level of its own with an
  even step stops the program with a fault ([engine.md](engine.md#paths-the-adapter-does-not-reach)).

`void psion_game_set_easy(struct psion_engine *eng, int on)`
: Easy mode, as Psion's key E sets it. Here it only widens level 0's
  random choice. The UCI program sets it on.

## Callbacks

### The host

```c
struct psion_host {
    void (*poll)(void *ctx);
    void (*make)(void *ctx, uint16_t move);
    void (*move)(void *ctx, uint16_t move);
    void (*notice)(void *ctx, const char *what);
};
void psion_set_host(struct psion_engine *eng, const struct psion_host *host, void *ctx);
```

Each callback gets the `ctx` given to `psion_set_host()`, so several
engines in one program can be told apart. A member left 0 isn't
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
: Called for each move made, in the search or the game. A caller can
  check a node limit here, to stop a search exactly at it. Keep it
  quick: it's called millions of times a second.

`move`
: Called for each move played in the game, the caller's or the
  engine's.

`notice`
: Called when the engine met a case Lang's code doesn't handle and went
  on in a way of its own (such as a king captured deep in a search),
  for the caller to report.

None of the callbacks may call into the engine other than
`psion_game_move_now()`, `psion_game_clock()` and the functions that
read its state (below).

### The reports

```c
struct psion_reports {
    void (*iteration)(void *ctx, uint8_t step, uint16_t low, uint16_t high);
    void (*root_move)(void *ctx);
    void (*line)(void *ctx, uint16_t score, const uint16_t *moves);
    void (*fail_low)(void *ctx, uint16_t low);
    void (*fail_high)(void *ctx, uint16_t high, uint16_t move);
};
void psion_set_reports(struct psion_engine *eng, const struct psion_reports *reports, void *ctx);
```

What the search reports as it goes, each with the `ctx` given to
`psion_set_reports()`. A member left 0 isn't called, and `reports = 0`
turns the reports off.

`iteration`
: An iteration begins: its step (`psion_game_iteration()`), and the
  window of its scores.

`root_move`
: The search of a root move begins.

`line`
: A new best line at the root: its score and its moves, move words
  ending in 0, at most `PSION_LINE_MAX` (20). When strict, 8 at most.

`fail_low`, `fail_high`
: No root move got above the window's lower end, or this move reached
  its upper end. The iteration is searched again without that end.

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

`int psion_book_walk(int (*visit)(const uint16_t *path, int n, int subtree, void *ctx), void *ctx)`
: Goes through every entry of the opening book, depth first, without an
  engine. For each, `visit()` gets the move words from the start
  position to it, its own the last (`n` of them, at most
  `PSION_BOOK_DEPTH_MAX`), and whether it has moves after it. The walk
  stops when `visit()` returns non-zero, and returns that. The UCI
  program uses it to find whether a FEN is a book position, so that
  it can set it up as the book's moves to it.

## Faults

```c
__attribute__((noreturn)) void psion_fault(const char *what);
```

The program must define this function. The engine calls it when Lang's
code would go astray: a list or an address outside its data, or a case
it doesn't handle. It's the one call out without a context. It must not
return; the UCI program prints the message and exits.
