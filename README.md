# Psion Chess as a UCI engine, in C

<p align="center">
  <img src="screenshot.png" alt="Psion Chess 2.13 for MS-DOS"><br>
  <em>The original program (this project keeps only its engine)</em>
</p>

Psion Chess (Richard Lang, 1985) was one of the strongest chess programs
of its time. This project is the chess engine of Psion Chess 2.13 for
MS-DOS, translated to portable C, with a front end that speaks the standard UCI
and xboard protocols.
On current hardware it is about 500 times faster
than when it ran on the hardware of its days.

It succeeds psion-uci (see the branch psion-uci in this repository), which ran the original program in
an embedded DOSBox and drove it by pressing keys. Without DOSBox the engine searches 10 to
17 times as fast, and so plays much stronger.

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
- `-V`, `--verbose`: augment the UCI output with lots of diagnostics
  written to stderr. Equivalent to issuing the UCI command `debug on`.
- `--strict`: play exactly like Psion Chess 2.13 (i.e. without the small [changes](#Changes) listed below). See also [docs/strict-mode.md](docs/strict-mode.md).

### Supported UCI commands

`uci`, `isready`, `ucinewgame`, `position startpos|fen ... [moves ...]`,
`go` `wtime`, `btime`, `winc`, `binc`, `movestogo`, `movetime`, `depth`,
`nodes`, `mate`, `infinite`, `ponder` (the first limit reached ends the
search), `searchmoves` (then the book is not used), `ponderhit`, `stop`, `setoption`, `debug on|off` and `quit`.

### xboard

Until it receives `uci`, the engine speaks the xboard protocol (CECP
version 2), so it also works in XBoard, WinBoard and other xboard GUIs.
It plays games with a clock, a fixed time or depth, sends thinking
output, analyses (`analyze`) and takes positions (`setboard`). See
[docs/xboard.md](docs/xboard.md) for the commands.

### UCI options

- `Ponder`: for GUIs that only let an engine ponder if it offers it.
- `OwnBook` (default true): whether the engine plays the moves of
  Psion's opening book (see [Opening book](#opening-book)).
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
- Without a clock Psion's depths are even: `go depth 5` searches to
  depth 6. Psion ends its search as soon as it has found a mate, so `go
  mate 2` can also give a mate in 3.
- Searches without a clock (`go movetime`, `infinite`, `depth`, `nodes`
  or `mate`) use a slightly different algorithm, which may lead to
  different `info` lines or a different `bestmove`. Psion's search has
  two kinds of iteration: a plain one and one that ends in two extra
  plies of selective search. With a clock Psion starts with the first
  kind and then, after a while, alternates between the two. Without a
  clock Psion searches at its level *Infinite*, which only uses the
  second kind.
- Limitations of `info` lines:
  - Psion's score has a resolution of about 4 centipawns.
  - The engine reports the searches of the second kind as even depth
    searches, although this is technically not quite correct: they are
    a shallower version of the search one depth higher.
- Psion searches to a fixed maximum depth (15 plies nominally, reported
  as depth 14) and moves as soon as it is reached, whatever the time
  left. So in a locked pawn ending, with few moves per ply (like Fine
  70), Psion moves almost instantly, independently of the actual time
  control. This depth limit, which inherently limits Psion's ability to
  understand certain positions, is part of Psion's program and is left
  as it is.
- Psion's evaluation does not know insufficient material: it scores a
  lone bishop or knight against a bare king as about three pawns up. The
  engine does say that such games are drawn (`info string Draw by the
  rules (insufficient material)`), and then plays on if the GUI asks for
  a move.

### Opening book

Psion comes with its own opening book of 3,691 moves, with lines up to
23 plies deep.

### Changes ###

The engine in its default mode fixes some small bugs and quirks in the interaction
of Psion's search with its environment. Three very rare
issues with Psion's search itself that may lead to an engine crash or freeze have
also been fixed (these fixes apply even when the engine is started with
`--strict`).

- _Each search stands on its own._ Psion carries its killer moves
  from one search to the next, so a search
  depends on what came before it. Here the same position and `go`
  always give the same search.
- _A FEN is now set up with the correct move number._ This
  influences Psion's search, as its evaluation has terms depending on
  the move number.
- _The opening book is now also consulted after a FEN setup._
- _A search ends once it has searched all it can_ (when every move
  repeats a position, or at the deepest iteration), instead of
  repeating its last iteration until it is stopped.
- _Bug fix:_ the engine now uses the correct rules for terminating
  the game (bugs 1, 6 and 7; see also
  [docs/strict-mode.md](docs/strict-mode.md#in-more-detail)), and it no
  longer refuses to search after a draw (bug 8).
- _Bug fix:_ deep in a search, a king could move next to the
  other king ([docs/bugs.md](docs/bugs.md), bug 2).
- _Bug fix, also with `--strict`:_ in positions with very many moves
  the move lists overflowed and the engine crashed (bugs 3 and 4).
- _Bug fix, also with `--strict`:_ when a king was captured deep in a
  search, which bug 2 allows, Lang's code ran off the end of its piece
  list. Such a position is now scored as lost for the side without a
  king.
- _Bug fix, also with `--strict`:_ at level Infinite, a search in which
  every move repeats a position could not be stopped (bug 5).

### Time allocation

Psion's own time management depends on the user selecting a level L,
the number of seconds per move. It plays at a fictitious time control of
20 moves per 20\*L seconds, and then repeatedly 10 moves per 10\*L
seconds. Depending on how the searches go, individual moves take more or
less than L seconds.

That is not flexible enough for the full range of UCI time controls.
So, for every move, the front end computes a nominal time and a cutoff
time and gives them to the engine, and leaves it to Psion to decide when
to stop the search within these limits.

### Speed

On an Intel Core i5-1135G7 the engine searches about 2 million nodes per
second in the middle game, 10 to 17 times as fast as psion-uci.

For comparison, Richard Lang's program won the 1987 World
Microcomputer Chess Championship (Rome) searching "about 4000 nodes per
second on a 28 MHz 68020" (Kaare Danielsen's report in the ICCA
Journal, quoted on the [Chess Programming
Wiki](https://www.chessprogramming.org/Psion)). This engine searches
some 500 times as many nodes per second.

### Strength

The engine rates about 2060 on the CCRL Blitz scale (tested against four engines from the CCRL list). See [docs/strength.md](docs/strength.md).

## Building

Requirements: gcc, g++ and GNU make (Linux), or the Xcode command line
tools (macOS); Python 3 for the tests. No other libraries, and none of
Psion's files: the engine's data is in `psion_engine/data.c` and `data.h`.

    make                # ./psion
    make check          # unit tests
    make sanitize       # the unit tests under the address and undefined-behaviour sanitizers
    make integration    # UCI tests against ./psion
    make equiv          # the same searches as tests/equiv*.expected, make by make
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

## How to use the Psion engine

The translated Psion engine is compiled as a library `libpsionengine.a`.
The interface `psion_engine.h` is documented in [api.md](docs/api.md).
It tries to stay reasonably close to the interaction of Richard Lang's original Psion engine with the graphical
interface of the 1985 Psion Chess program (which is not translated). The UCI adapter is implemented using only this interface.

## How it was made, and how it is checked

The engine is Lang's code, first translated mechanically from the 8086
code to C (the lifter, `tools/lift.py`, now at the tag `port-tools`),
then rewritten by hand routine
by routine, each checked against the translation at every call
([docs/porting/plan.md](docs/porting/plan.md), phases 2 to 7). Since
phase 8 the translation is gone from the repository, and the checks are
those of what the program does:

- `make validate` against psion-uci, make by make
  ([docs/uci.md](docs/uci.md#validation)). `make ref` builds the
  reference first: psion-uci with `validation/reference.patch`, cloned
  from `$(PSION_UCI)` (by default `../PSION/psion-uci`; or this
  repository itself, whose branch `psion-uci` has it) into `ref/`. It
  needs Psion's files, from `$PSION_DIR` or psion-uci's `data` directory.
- `make equiv` against the program before a change.

CI (`.github/workflows/ci.yml`) builds for Linux, Windows and macOS, runs
the unit, equivalence and integration tests, runs the unit tests under
the sanitizers (`make sanitize`), and runs `make validate` with Psion's
files. `make data` generates `psion_engine/data.c` and `data.h`
from Psion's files.

[docs/engine.md](docs/engine.md) describes the engine as it is, and
[docs/uci.md](docs/uci.md) the front end and how it differs from
psion-uci.

## Layout

Code that comes from Lang's engine is kept apart from the code written
for this project. They meet only through `psion_engine/psion_engine.h`, and
are linked together at the end (see
[docs/porting/plan.md](docs/porting/plan.md#separation-of-the-engine-and-the-adapter)).

| Directory | Contents |
|---|---|
| `psion_engine/` | Lang's engine in C, rewritten by hand (`movegen.c`, `evaluate.c`, `sliders.c`, `evalend.c`, `attacks.c`, `attacked.c`, `escape.c`, `rootlist.c`, `helpers.c`, `schedule.c`, `lines.c`, `ply.c`, `tables.c`, `kings.c`, `pawns.c`, `repeat.c`, `makemove.c`, `plies.c`, `search.c`, `board.c`, `book.c`, `setup.c`, `report.c`, `words.c`), the game (`game.c`), its memory (`engine.c`) and data (`data.c`, from `tools/gendata.py`), and its interface header |
| `adapter/` | The xboard and UCI front ends, the functions the engine calls and the engine itself (`host.c`) |
| `tools/` | Extraction and the data generator (`make data`); the code map and the lifter are at the tag `port-tools` |
| `tests/`, `validation/` | Tests, and the patches for the reference |
| `docs/` | The engine as it is: [architecture](docs/engine.md), [the engine's interface](docs/api.md), [UCI front end](docs/uci.md), [xboard front end](docs/xboard.md), [strict mode](docs/strict-mode.md), [Lang's tables](docs/data-tables.md), [strength](docs/strength.md), [Psion's bugs](docs/bugs.md) |
| `docs/porting/` | How the port was made: [plan](docs/porting/plan.md), [code map](docs/porting/code-map.md), [addresses](docs/porting/addresses.md), [lifter](docs/porting/lifter.md), [harness](docs/porting/harness.md), [stack use](docs/porting/stack.md), [data](docs/porting/data.md) |

`adapter/chess.cpp` and `chess.h` come from psion-uci, and
`tests/unit/test_chess.cpp` is psion-uci's, less the tests of its file
handling and of what only a program driving Psion's screen needed. `adapter/uci.cpp` and `adapter/nodes.cpp` follow psion-uci's
`psion.cpp` and `nodes.cpp`, and `tests/uci_test.py` is psion-uci's,
less some tests. They are all by the same author. (psion-uci is GPL only
because of DOSBox.)

## Licence

MIT (see [LICENSE](LICENSE)), except for:

- **`psion_engine/`**: Richard Lang's engine, translated to C (including a very
  small amount of glue code), and its data.
  Lang kept its copyright and, in October 2026, allowed it to be freely
  distributable.
- **The patches in `validation/`**: GPL (version 2), because they patch
  psion-uci's DOSBox sources.

Psion's own code (graphics, input/output) is not translated: the adapter
talks to the engine directly.

PSION is a trademark of its owner. This project is not affiliated with,
endorsed by or sponsored by the owner of the PSION trademark or by
Psion's successors; the name is used only to identify the original 1985
program whose engine it contains.
