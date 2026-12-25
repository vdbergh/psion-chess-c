# Psion Chess as a UCI engine, in C

<p align="center">
  <img src="screenshot.png" alt="Psion Chess 2.13 for MS-DOS"><br>
  <em>The original program (this project keeps only its engine)</em>
</p>

Psion Chess (Richard Lang, 1985) was one of the strongest chess programs
of its time. This project is the chess engine of Psion Chess 2.13 for
MS-DOS, translated to portable C, with a front end that speaks the UCI
protocol, so that it can be used in any modern chess GUI.

The engine is Lang's: his routines, his data and his search. Only
Psion's own code around it (screen, keyboard, files) is left out: the
front end takes its place.

It succeeds psion-uci (now private), which ran the original program in
an embedded DOSBox and drove it by pressing keys. The version numbers go
on from psion-uci's (v3.6.3). Without DOSBox the engine searches 10 to
17 times as fast, and so plays much stronger.

As far as the search is concerned, the engine differs from Psion's
original code in these points, none of which changes its strength. With
the option `--strict` it plays as Psion 2.13 (and as psion-uci), except
for the points marked "also with `--strict`"
([docs/strict-mode.md](docs/strict-mode.md) has the details):

- **Each search stands on its own.** Psion carries its killer moves
  from one search to the next (including those left by the quick
  scoring of the user's moves when the user's turn begins), so a search
  depends on everything before it. Here the same position and `go`
  always give the same search.
- **A FEN is now set up with the correct move number.** Psion's
  evaluation has terms depending on the move number, so a FEN used to be
  searched differently from the same position reached by moves. Now both
  give the same search, apart from repetitions of earlier positions,
  which a FEN doesn't give.
- **The opening book** is now also consulted after a FEN setup.
- **Bug fix:** the engine now uses the correct rules for terminating
  the game (see [docs/strict-mode.md](docs/strict-mode.md#in-more-detail)).
- **Bug fix:** deep in a search, a king could move next to the
  other king ([docs/bugs.md](docs/bugs.md), bug 2).
- **Bug fix, also with `--strict`:** in positions with very many moves
  the move lists overflowed and the engine crashed (bugs 3 and 4).
- **Bug fix, also with `--strict`:** when a king was captured deep in a
  search, which bug 2 allows, Lang's code ran off the end of its piece
  list. Such a position is now scored as lost for the side without a
  king.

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
- `--strict`: plays exactly as Psion Chess 2.13, without the changes
  listed at the top. See [docs/strict-mode.md](docs/strict-mode.md).
- `--movetime MS`: in the interactive mode (below), Psion's time per
  move in milliseconds (default 5000).

### Supported UCI commands

`uci`, `isready`, `ucinewgame`, `position startpos|fen ... [moves ...]`,
`go` `wtime`, `btime`, `winc`, `binc`, `movestogo`, `movetime`, `depth`,
`nodes`, `mate`, `infinite`, `ponder` (the first limit reached ends the
search), `searchmoves` (then the book is not used), `ponderhit`, `stop`, `setoption`, `debug on|off` and `quit`.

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
  engine does end such games, by the rules (`info string Game over
  (insufficient material)`).

### Opening book

Psion comes with its own opening book of 3,691 moves, with lines up to
23 plies deep. It is part of the engine's data. Where the book has
several moves, it chooses among them at random, as in Psion, some moves
more often than others, so games vary. A position given as a FEN that
is in the book gets its book moves too.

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

The engine rates about 2060 on the CCRL Blitz scale (v4.7 2062 ± 19,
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
to stop the search within these limits.

### Interactive mode

Started without the `uci` command, the program reads moves like `e2e4`
from stdin, and Psion replies to them after thinking a fixed time per
move (5 seconds, or `--movetime`). Moves typed
while Psion thinks are answered after its move. The game ends by the
rules, or with `--strict` as Psion 2.13 ends it.

## Building

Requirements: gcc, g++ and GNU make (Linux), or the Xcode command line
tools (macOS); Python 3 for the tests. No other libraries, and none of
Psion's files: the engine's data is in `psion_engine/data.c` and `data.h`.

    make                # ./psion
    make check          # unit tests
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
  from `$(PSION_UCI)` (by default `../PSION/psion-uci`) into `ref/`. It
  needs Psion's files, from `$PSION_DIR` or psion-uci's `data` directory.
- `make equiv` against the program before a change.

CI (`.github/workflows/ci.yml`) builds for Linux, Windows and macOS, runs
the unit, equivalence and integration tests, and runs `make validate`
with Psion's files. `make data` generates `psion_engine/data.c` and `data.h`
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
| `psion_engine/` | Lang's engine in C, rewritten by hand (`movegen.c`, `evaluate.c`, `sliders.c`, `evalend.c`, `attacks.c`, `attacked.c`, `escape.c`, `rootlist.c`, `helpers.c`, `schedule.c`, `lines.c`, `ply.c`, `tables.c`, `kings.c`, `pawns.c`, `repeat.c`, `makemove.c`, `plies.c`, `search.c`, `board.c`, `book.c`, `setup.c`, `report.c`), the game (`game.c`), its memory (`engine.c`) and data (`data.c`, from `tools/gendata.py`), and its interface header |
| `adapter/` | The UCI front end, the functions the engine calls and the engine itself (`host.c`) |
| `tools/` | Extraction and the data generator (`make data`); the code map and the lifter are at the tag `port-tools` |
| `tests/`, `validation/` | Tests, and the patches for the reference |
| `docs/` | The engine as it is: [architecture](docs/engine.md), [UCI front end](docs/uci.md), [strict mode](docs/strict-mode.md), [Lang's tables](docs/data-tables.md), [strength](docs/strength.md), [Psion's bugs](docs/bugs.md) |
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
