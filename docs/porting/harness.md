# The harness

> **History.** The harness, and the lifted code it ran, were retired in phase 8 (2026-12-15, see
> [plan.md](plan.md)): the game loop is `psion_engine/game.c`, and the checks are `make validate` and `make equiv`. This note describes how the port was made and
> checked up to then; the files it names are in the git history.

How the port plays games: Lang's own game loop runs in the lifted code,
and the adapter (`adapter/game.c`) takes over at a few places in it.
This note also describes how that was checked against psion-uci.

## Psion's memory at start-up

`psion_load_memory()` (`adapter/psionmem.c`) builds the data segment
as Psion's start-up leaves it. It once read Psion's files; now it takes
the same data from `psion_engine/data.c` and `adapter/psion_data.c` (see
[uci.md](../uci.md#psions-data)). In the UCI program,
`psion_views_load()` then takes the engine's structures out of it, into
their own objects (see [data.md](data.md#order-of-work), step 4); the
validation's builds keep them in the segment.

(Since phase 12 all of this is gone: `psion_engine_new()` sets the few
bytes that are not 0. See [plan.md](plan.md).)

- **The data segment** is the load image of `Chess2.ovl` from `9B80` on
  (`tools/extract.py` explains the offset).
- **`4038`..`47CD`** is a block of `Chess7.ovl` (file offset `000C`,
  `0796` bytes): Psion's texts and the letters of its keys. Psion's
  start-up code copies it there, and the engine compares keys with the
  letters at `4038`.

Psion's start-up does more than that: its runtime variables, far
pointers, display data, and the letters of the key table at `0682` and
of the pieces at `0358`. None of these is read by the engine on the
way to the input loop. This was checked with the access hook of the
machine model (`-DPSION_ACCESS`):
- From `23B5` to the input loop, the engine reads 7,175 bytes before it
  writes them, and all have the values of a DOSBox dump at `23B5`.
- At the input loop, the 11,606 bytes the engine has touched agree with
  a DOSBox dump there, apart from the clock count `5A7C` and the stack
  below SP.

## The game loop

Lang's game loop runs from `23B5` (start of a game) for ever:

| Offsets | What |
|---|---|
| `23B5`..`240B` | Start of a game: tables, the board, level 3 |
| `240B`..`2420` | A move has been played: display, repetition check; `2420` resets SP to `947C` |
| `2428`..`2447` | Psion's turn (two-player mode `7262` = `80` off, and `5A72` xor `725B`): `244A` calls the search (`0FFD`) |
| `2451`..`2474` | Psion plays the move the search left (make, `0C26` records it) |
| `24B1`..`2554` | The user's turn: the legal moves (list at `7C32`), pondering on the predicted reply unless easy mode (`725E`) is on (`252F` calls the search) |
| `2591`..`25AC` | The input loop: `055C` polls the keyboard; a key goes through the key table at `0682` (`25B0`..`25D2`: `call bx`), a move to `2606` |
| `2606`..`261E` | A move typed: make, `0C26`, and on at `240B` |

It was first run in the lifted code, which the adapter entered and
stopped at stop points (`tools/lift.py --stops`). Since 2026-12-14 it
is C, rewritten by hand: `psion_engine/game.c`, with the parts of Psion's
input it needs:
- the input (`055C`): a key, Enter on a from-square and a to-square;
- the promotion prompt (`0703`);
- the keys that act at once (`0861`; only `$`, the new game at `08DC`,
  is used);
- the wait at the end of a game (`0CF3`);
- the key handlers the adapter uses: `C`, `2`, `E`, `L`, `T`, and set-up
  mode (F3, and in it `E`, `C`, the piece letters and F3).

There is no keyboard. Where Lang's code polls it for a key, the loop
returns to its caller, and the caller gives the key by calling the
function for it (`psion_game_...()`, see `psion_engine/psion_engine.h`); the
key then goes through Lang's handling as from the poll. The loop also
returns at the call of the search (`244A`) and at its return (`244D`).
The routines the loop calls are C as well: those rewritten by hand with
Lang's registers (make, the evaluation, the move generator, the search,
the helpers), and readable C for the board's set-up (`psion_engine/board.c`),
the book (`book.c`) and what is shown (`display.c`: the drawing, which
was Psion's compiled code, is gone; what the routines keep in memory,
and Psion's messages through the stub `35C0`, remain). The memory is
what Lang's code leaves, but for the dead stack below SP. Psion's pondering
(easy mode off) and the keys the adapter does not use are not there:
the engine faults on them.

The check of the C loop against the lifted one: the same UCI session
(29 positions in the order of `tests/validate_uci.py`, with takebacks,
new games, set-ups from FENs with and without castling rights, Black
to move, promotions and underpromotions, mates, a stalemate, a draw by
repetition, an illegal position, an illegal move and book moves) gave
the same 64 KB data segment at the start of each of its 23 searches,
byte for byte, and the same makes, with Psion's clock and the waiting
time added to `714E` (the inputs that depend on the wall clock) left
out in both. With the routines it calls in C too, the same holds but
for the dead stack (`9000`..`947B`, and start-up's below `988A`), where
the lifted routines left return addresses and saved registers.

`adapter/game.c` gives the loop psion-uci's commands, as the UCI
program does (see [uci.md](../uci.md)):

- **A move:** F3 F3, Enter on the from-square and on the to-square,
  and the piece at the promotion prompt.
- **A search:** `C` takes the loop to the call of the search (`244A`);
  the search runs to `244D`, then Psion plays its move and goes back
  to the input loop. MOVE-NOW is the key `M` from the poll (`35CD`),
  handled by the engine as in Psion (`0632` sets `5A6D`). There is also
  a stop from the make hook, which sets `5A6D` (and `7262` = 0) as
  MOVE-NOW does, for a search that does not poll.

`game_new()` starts Psion from its files, goes to the input loop, and
sets up easy mode, two-player mode and level *Infinite*, as psion-uci
does. A new game re-reads the files; Psion's own new game (`$`, via
`08DC` and `23D1`) is not used there.

## The random counter `714E`

`714E` counts the passes of the input loop (`25A5`) while Psion waits
for a key. `4186` turns it into pseudo-random numbers. The book uses
them for its choice between moves (`4358`), and so does the iteration
loop at level 0. So Psion's book moves depend on how long the user
took to type, in psion-uci too. The searches at level *Infinite* do not
use it. For checking against a recording the harness copies it from
the recording.

## Checking against psion-uci

`tests/selfplay.sh DIR` records a game in which the reference
(psion-uci with `validation/reference.patch`, normal core) plays both
sides in one session, from the start position (`--moves` for an
opening, `--plies`, `--movetime`). It writes the UCI commands sent to
`DIR/script.uci`, and `build/psion-harness game DIR/script.uci DIR`
then plays the same game with the port.

For each search the harness gives the MOVE-NOW key and the clock ticks
at the recorded polls. It also sets the level as psion-uci does (11 at
MOVE-NOW, *Infinite* again before each search), and checks:

- **The inputs of the search:** the bytes it reads before it writes
  them. They must have the values of the DOSBox dump at `244A`. The
  clock count `5A7C` and the time account `7268` are left out (see
  below).
- **Every make**, in order, and the move played.

The bytes the engine touched are also compared at `244D`, for
information. The known differences there are dead data:
- the stack and move lists (timer interrupt frames in DOSBox);
- start-up's stack;
- the time targets of level 11.

Results (2026-12-12), all searches exact:

| Game | Searches | Makes | Notes |
|---|---|---|---|
| 1.a4 h5, 16 plies, 500 ms | 16 | 380K | castling |
| 1.e4 from the book, 30 plies, 500 ms | 30 | 369K | Psion's book moves |
| 1.b4 e5, 30 plies, 1 s | 30 | 1312K | |

**The clock.** In DOSBox the timer interrupt can come at any
instruction. In the port, ticks come at the polls. The search saves
and restores `5A7C` around a routine that polls, so the two now and
then lose a tick differently, and the time account `7268` drifts by a
few of Psion's seconds over a game. That matters only at the timed
levels, which the adapter does not use.

## What psion-uci does differently

psion-uci keeps one Psion session for all games. For a position that
does not extend the game, it takes moves back (`t`, up to 100 plies) or
starts a new game (`$`). It enters moves with the cursor keys. So in
the next games of a session Psion still has the killers and move lists
of the earlier ones, which a fresh start does not have; with them the
searches differ. A test with several games in one psion-uci session
therefore matches only its first game; the self-play test checks a
whole game in one session instead.
