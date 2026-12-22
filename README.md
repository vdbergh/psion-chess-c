# Psion Chess as a UCI engine, in C

<p align="center">
  <img src="screenshot.png" alt="Psion Chess 2.13 for MS-DOS"><br>
  <em>The original program (this project keeps only its engine)</em>
</p>

Psion Chess (Richard Lang, 1985) was one of the strongest chess programs
of its time. This project is the chess engine of Psion Chess 2.13 for
MS-DOS, translated to portable C, with a front end that speaks the UCI
protocol, so that it can be used in any modern chess GUI.

The engine is Lang's: his routines, his data and his search, which make
the same moves in the same searches as the original program. Only
Psion's own code around it (screen, keyboard, files) is left out: the
front end takes its place.

It succeeds psion-uci (now private), which ran the original program in
an embedded DOSBox and drove it by pressing keys. The version numbers go
on from psion-uci's (v3.6.3). Without DOSBox the engine searches 10 to
17 times as fast, and so plays much stronger. The `Keep State` option
gives psion-uci's behaviour (see [UCI options](#uci-options)).

Psion Chess is playing at Lichess as
[psion-chess](https://lichess.org/@/psion-chess). Feel free to
[challenge](https://lichess.org/?user=psion-chess#friend) it
(no account needed).

## Running

### Quick start

Download and unpack the latest [release
package](https://github.com/vdbergh/psion-chess-c/releases/latest) for
your OS, and point your GUI to the `psion` executable it contains
(`psion.exe` on Windows). The engine needs no other files.

*Note:* the macOS binary is unsigned. This means that you may need to run

    xattr -dr com.apple.quarantine psion-chess-c-v4.4-macos-arm64

once in the directory where you unpacked the package (with the version
you downloaded in the name) to get it to run. A self-compiled binary is
not affected by this restriction. See [Building](#building).

### Command line options

- `-v`, `--version`: print the version and exit.
- `-h`, `--help`: list the options and exit.

<details>
<summary>More options</summary>

- `-V`, `--verbose`: augment the UCI output with lots of diagnostics
  written to stderr. Equivalent to issuing the UCI command `debug on`.
- `--tm-options`: expose the UCI options that tune the time Psion is
  given for a move (`TM Moves`, `TM Moves Sudden Death`, `TM Moves
  Slope`, `TM Moves Min`, `TM Increment`, `TM Scale`, `TM Target`, `TM
  Max Share`; see [docs/uci.md](docs/uci.md)).
- `--clock-factor K`: run Psion's clock K times faster than the wall
  clock (1 to 1000, default 300).

</details>

### Supported UCI commands

`uci`, `isready`, `ucinewgame`, `position startpos|fen ... [moves ...]`,
`go` `wtime`, `btime`, `winc`, `binc`, `movestogo`, `movetime`, `depth`,
`nodes`, `mate`, `infinite`, `ponder` (the first limit reached ends the
search), `ponderhit`, `stop`, `setoption`, `debug on|off` and `quit`.

### UCI options

- `Ponder`: for GUIs that only let an engine ponder if it offers it.
- `Keep State` (default off): behave as psion-uci, that is as Psion 2.13
  itself. With `Keep State` off (the default):
  - each search stands on its own: the same `position` and `go` give
    the same search whatever came before. In Psion the killer moves and
    the random number carry over from one search to the next, even
    through new games; with `Keep State` they do.
  - the principal variation goes to the deepest ply searched (up to 20
    moves). Psion shows 8 moves at most.
  - the game ends by the rules: a threefold repetition (with the same
    castling and en passant rights), and the fifty-move rule counted
    from the halfmove clock of a FEN. With `Keep State` the game ends as
    Psion ends it (see [Limitations](#limitations)).
  - some minor bugs in the original Psion code, found during porting,
    are fixed ([docs/bugs.md](docs/bugs.md)).

  Either way the search is Psion's, and plays as strongly.
- `Move Overhead` (ms, default 10): the estimated _average_ time between
  the moment that the engine stops searching and the moment that the
  opponent actually sees the move via the GUI or the network. Increase
  it if the engine loses on time, for example when playing fast games
  over a slow network or on a busy machine.
- `Clock Buffer` (ms, default 100): the engine tries to leave at least
  this much time on the clock after every search. This is only a
  protection against exceptional events such as an occasional dropout
  on a busy machine. Systemic overhead should be taken care of by `Move
  Overhead`.

### Limitations

Most of these are Psion's own, and are kept, since the engine plays as
Psion does.

- Chess960 is not supported.
- `go searchmoves` is ignored.
- Without a clock Psion's depths are even: `go depth 5` searches to
  depth 6. Psion ends its search as soon as it has found a mate, so `go
  mate 2` can also give a mate in 3.
- Psion searches a position set up from a FEN differently from the same
  position reached by playing moves (the piece lists are ordered
  differently, which influences the order in which moves are
  generated). So it may give different `info` lines and choose another
  move.
- Searches without a clock (`go movetime`, `infinite`, `depth`, `nodes`
  or `mate`) use a slightly different algorithm, which may lead to
  different `info` lines or a different `bestmove`. Psion's search has
  two kinds of iteration: a plain one and one that ends in two extra
  plies of selective search. With a clock Psion starts with the first
  kind and then, after a while, alternates between the two. Without a
  clock Psion searches at its level *Infinite*, which only uses the
  second kind.
- Limitations of `info` lines:
  - The node count is the number of Psion's writes to its search board,
    halved; it is within 0.5% of the true number of nodes.
  - Psion's score has a resolution of about 4 centipawns.
  - The engine reports the searches of the second kind as even depth
    searches, although this is technically not quite correct: they are
    a shallower version of the search one depth higher.
  - With `Keep State` the principal variation has 8 moves at most.
- Psion does not use its opening book after a position set up from a
  FEN (other than the start position).
- Psion searches to a fixed maximum depth (15 plies nominally, reported
  as depth 14) and moves as soon as it is reached, whatever the time
  left. So in a locked pawn ending, with few moves per ply (like Fine
  70), Psion moves almost instantly, independently of the actual time
  control. This depth limit, which inherently limits Psion's ability to
  understand certain positions, is part of Psion's program and is left
  as it is.
- The move to ponder on (`bestmove ... ponder ...`) is the second move
  of Psion's principal variation, so there is none after a book move or
  a fail high.
- Psion does not recognise insufficient material. It plays on and even
  scores a lone bishop or knight against a bare king as about three
  pawns up. GUIs should end such games themselves.
- With `Keep State`, the game ends as in Psion:
  - Psion ends the game itself at a threefold repetition and after 50
    moves without a capture or pawn move, and then refuses to play on.
    A GUI that continues gets `bestmove 0000`, after `info string Game
    over (Psion shows DRAW)`.
  - Psion's fifty-move count starts at 0 from a FEN: the FEN's halfmove
    clock is ignored.
  - Psion does not take castling and en passant rights into account when
    it detects a threefold repetition. So in very rare cases it
    incorrectly declares a draw (e.g. after a rook has moved away and
    back, losing its castling right) and refuses to play on.

### Opening book

Psion comes with its own opening book of 3,691 moves, with lines up to
23 plies deep. It is part of the engine's data. By default the book's
choice depends only on the position; with `Keep State` it is random, as
in Psion.

### Speed

On an Intel Core i5-1135G7 the engine searches about 2 million nodes per
second in the middle game, 10 to 17 times as fast as psion-uci. On the
same machine psion-uci ran the 8086 program at roughly 190 million 8086
instructions per second; an original IBM PC (8088, 4.77 MHz) managed
about 0.3 million.

For comparison, Richard Lang's program won the 1987 World
Microcomputer Chess Championship on a 68020 at 12 MHz, about 2 million
instructions per second. psion-uci already ran some 60 to 120 times
faster than that, and this engine is again 10 to 17 times faster. This
is only a rough figure: the 1987 program was the 68000-family version,
not this 8086 one, and a 68020 instruction (32-bit) does more work than
an 8086 one (16-bit, segmented memory).

### Strength

The engine rates about 2060 on the CCRL Blitz scale (v4.3 2062 ± 19,
against four engines from the CCRL list, at CCRL's time control scaled
to the test machine), against 1782 for psion-uci v3.6.3. The search is
Psion's in both; the difference comes from speed. The matches are in
[docs/strength.md](docs/strength.md).

### Time allocation

Psion's own time management depends on the user selecting a level L,
the number of seconds per move. It plays at a fictitious time control of
20 moves per 20\*L seconds, and then repeatedly 10 moves per 10\*L
seconds. Depending on how the searches go, individual moves take more or
less than L seconds.

That is not flexible enough for the full range of UCI time controls.
So, for every move, the front end computes a nominal time and a cutoff
time and gives them to the engine, and leaves it to Psion to decide when
to stop the search within these limits. Time is counted in Psion's
seconds, its clock running 300 times as fast as in 1985 (see
`--clock-factor`).

### Interactive mode

Started without the `uci` command, the program reads moves like `e2e4`
from stdin, and Psion replies to them at its own level.

## Building

Requirements: gcc, g++ and GNU make (Linux), or the Xcode command line
tools (macOS); Python 3 for the tests. No other libraries, and none of
Psion's files: the engine's data is in `engine/data.c`.

    make                # ./psion
    make check          # unit tests
    make integration    # UCI tests against ./psion
    make equiv          # the same searches as tests/equiv.expected, make by make
    make TARGET=windows # psion.exe, with MinGW-w64 (x86-64, posix threads)
    make LTO=1          # with link-time optimisation, about 6% faster
                        # (the Linux and Windows releases are built so)

### Prebuilt executables

Released versions can be downloaded from the [*Releases*
page](https://github.com/vdbergh/psion-chess-c/releases). Each package
holds the executable, this README, the licence and the documentation:

- `psion-chess-c-VERSION-linux-x86_64.tar.gz`: a statically linked
  executable that runs on any x86-64 Linux.
- `psion-chess-c-VERSION-windows-x64.zip`: `psion.exe` for 64-bit
  Windows.
- `psion-chess-c-VERSION-macos-arm64.tar.gz`: for macOS on Apple Silicon.
  It is not signed by Apple (see [Quick start](#quick-start)).

In addition, every push is built by GitHub Actions: the packages are on
the run's page under *Actions*, *Artifacts* (for 90 days, and only when
logged in to GitHub).

## How it was made, and how it is checked

The engine is Lang's code, first translated mechanically from the 8086
code to C (the lifter, `tools/lift.py`), then rewritten by hand routine
by routine, each checked against the translation at every call
([docs/porting/plan.md](docs/porting/plan.md), phases 2 to 7). Since
phase 8 the translation is gone from the repository, and the checks are
those of what the program does:

- `make validate` against psion-uci, make by make
  ([docs/uci.md](docs/uci.md#validation)). `make ref` builds the
  reference first: psion-uci with `validation/reference.patch`, cloned
  from `$(PSION_UCI)` (by default `../PSION/psion-uci`) into `ref/`. It
  needs Psion's files, from `$PSION_DIR` or psion-uci's `data` directory.
- `make equiv` against the program before a change.

CI (`.github/workflows/ci.yml`) builds for Linux, Windows and macOS, runs
the unit, equivalence and integration tests, and runs `make validate`
with Psion's files. `make data` generates `engine/data.c` from Psion's
files.

[docs/engine.md](docs/engine.md) describes the engine as it is, and
[docs/uci.md](docs/uci.md) the front end and how it differs from
psion-uci.

## Layout

Code that comes from Lang's engine is kept apart from the code written
for this project. They meet only through `engine/psion_engine.h`, and
are linked together at the end (see
[docs/porting/plan.md](docs/porting/plan.md#separation-of-the-engine-and-the-adapter)).

| Directory | Contents |
|---|---|
| `engine/` | Lang's engine in C, rewritten by hand (`movegen.c`, `evaluate.c`, `sliders.c`, `evalend.c`, `attacks.c`, `attacked.c`, `escape.c`, `rootlist.c`, `helpers.c`, `schedule.c`, `lines.c`, `ply.c`, `tables.c`, `kings.c`, `pawns.c`, `repeat.c`, `makemove.c`, `plies.c`, `search.c`, `board.c`, `book.c`), the game (`game.c`), its data (`data.c`, from `tools/gendata.py`), and its interface header |
| `support/` | Support for the engine: the parity of a byte, the node count (until phase 8 `machine/`, the model of the 8086) |
| `adapter/` | The UCI front end, the functions the engine calls (`host.c`, `psion_io.c`) |
| `tools/` | Extraction, the data generator; the code map and the lifter, kept as the record of phases 1 and 2 |
| `tests/`, `validation/` | Tests, and the patches for the reference |
| `docs/` | The engine as it is: [architecture](docs/engine.md), [UCI front end](docs/uci.md), [strength](docs/strength.md), [Psion's bugs](docs/bugs.md) |
| `docs/porting/` | How the port was made: [plan](docs/porting/plan.md), [code map](docs/porting/code-map.md), [addresses](docs/porting/addresses.md), [lifter](docs/porting/lifter.md), [harness](docs/porting/harness.md), [stack use](docs/porting/stack.md), [data](docs/porting/data.md) |

`adapter/chess.cpp` and `chess.h` come from psion-uci, and
`tests/unit/test_chess.cpp` is psion-uci's, less the tests of its file
handling. `adapter/uci.cpp` and `adapter/nodes.cpp` follow psion-uci's
`psion.cpp` and `nodes.cpp`, and `tests/uci_test.py` is psion-uci's,
less some tests. They are all by the same author. (psion-uci is GPL only
because of DOSBox.)

## Licence

MIT (see [LICENSE](LICENSE)), except for:

- **`engine/`**: Richard Lang's engine, translated to C, and its data.
  Lang kept its copyright and, in October 2026, allowed it to be freely
  distributable.
- **The patches in `validation/`**: GPL (version 2), because they patch
  psion-uci's DOSBox sources.

Psion's own code (graphics, input/output) is not translated: the port
plays Psion's keyboard and screen itself.

PSION is a trademark of its owner. This project is not affiliated with,
endorsed by or sponsored by the owner of the PSION trademark or by
Psion's successors; the name is used only to identify the original 1985
program whose engine it contains.
