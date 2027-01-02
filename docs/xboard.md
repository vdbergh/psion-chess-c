# The xboard front end

`./psion` speaks the xboard protocol (CECP, version 2) until it
receives `uci`, then UCI for the rest of the session
([uci.md](uci.md)). A UCI GUI sends `uci` first, so it gets the UCI
engine from the start. An xboard GUI gets the xboard engine: XBoard,
WinBoard, cutechess and Arena all work with it this way.

The front end (`adapter/xboard.cpp`) is like the UCI one in that it
knows no chess of its own. The engine decides which moves are legal,
whether the game is over, and what Psion plays
([api.md](api.md)). The notation (FEN, coordinate moves, scores) and
the time allocation are `adapter/chess.cpp`'s, shared with the UCI
front end. Psion plays in the default mode, with the fixes of
[bugs.md](bugs.md). `--strict` applies to UCI only.

## Commands

The features announced after `protover 2`: `setboard=1 usermove=1
ping=1 playother=1 analyze=1 time=1 san=0 draw=0 sigint=0 sigterm=0
reuse=1 colors=0 done=1`. Only the variant `normal` is supported.

The options are the UCI options of the same names
([README](../README.md#uci-options)), set with `option NAME=VALUE` (the
names without their spaces are taken too):

- `OwnBook` (check, default 1): whether Psion plays its book's moves.
  Analysis never uses the book.
- `Move Overhead` (spin, ms, 0 to 5000, default 10): the time kept back
  for each move for the GUI and the network.
- `Clock Buffer` (spin, ms, 0 to 5000, default 100): the time Psion tries
  to leave on the clock after each search.

A bad name or value gets `Error (bad option): ...`. The options stay
set over `new`.

| Command | What it does |
|---|---|
| `new` | A new game from the start position. Psion plays Black, the depth limit is cleared and the clocks are reset to the time control. |
| `force` | Psion plays neither side: moves are only recorded. |
| `go` | Psion plays the side to move, and moves now. |
| `playother` | Psion plays the side not to move. |
| `white`, `black` | Psion plays Black or White (protocol 1). |
| `usermove M`, or `M` alone | The opponent's move, in coordinate notation (`e2e4`, `e7e8q`, castling as the king's move). `Illegal move: M` if the engine does not take it. |
| `setboard FEN` | A position. On an error, `tellusererror Illegal position` and `Error (illegal position): setboard`, and the game is kept as it was. |
| `undo`, `remove` | Take back one or two moves. The game is set up again from its start. |
| `level MPS BASE INC` | The time control: `MPS` moves per control (0 for all), `BASE` in minutes or `minutes:seconds`, `INC` in seconds. |
| `st T` | A fixed time of `T` seconds per move, at most the clock (`time`). With `st 0`, the clock alone: the way GUIs give less than a second. |
| `sd D` | At most depth `D`. This also applies with a clock. |
| `time T`, `otim T` | Psion's and the opponent's clock, in centiseconds. |
| `?` | Move now: the search stops and its move is played. |
| `post`, `nopost` | Thinking output on (the default) or off. |
| `analyze`, `exit` | Enter or leave analysis mode. |
| `.` | In analysis, a `stat01:` line: the time, nodes, depth and the root move being searched. |
| `hint` | `Hint: M`: the reply Psion expects to its last move. |
| `bk` | The opening book's moves in the position, one per line, then an empty line. Only for a game from the start position. |
| `ping N` | `pong N`, once the commands before it are done. |
| `result` | The game is over: Psion stops playing it. |
| `quit` | Ends the program. |

`hard` and `easy` switch pondering on and off (off at the start).
`xboard`, `accepted`, `rejected`, `computer`, `name`, `rating`, `ics`,
`random` and `draw` are accepted and ignored. Psion doesn't offer or
accept draws. Any other command gets
`Error (unknown command): ...`.

## Playing

When Psion is on move (after `go`, `playother` or the opponent's move),
it searches and sends `move M`. In the book it plays the book's move at
once. The time for the move is given as in the UCI front end's default
mode: Psion's own time management, with a target and a limit from the
clock, as for UCI's `wtime`/`btime`/`winc`/`binc`/`movestogo`
([uci.md](uci.md)). With `st`, the search stops at that time. With no
clock and no `st`, it stops at `sd` if one is given, otherwise after
five seconds.

After its move, or the opponent's, the front end claims the result if
the game is over as the engine sees it. That is `1-0 {White mates}`,
`0-1 {Black mates}`, or `1/2-1/2 {...}` for stalemate, threefold
repetition, the fifty-move rule and insufficient material. A game that is
over is not searched.

## Pondering

After `hard`, Psion ponders once it has moved: it plays the reply it
expects (the one `hint` gives) on its board, and searches the position
after it with the times for its next move, held until the opponent
moves (`psion_game_time_ponder()`). Thinking output is sent as usual.

- If the opponent plays the expected move, that is a hit: the search
  goes on as Psion's search for its move (`psion_game_time_ponderhit()`),
  and the time pondered counts. With `st`, the time starts at the hit.
- Any other move stops the search. The expected move is taken back, the
  opponent's move is played, and Psion searches as without pondering.
- `easy`, and any command that changes the game (`force`, `new`,
  `result`, `undo`, ...), stop pondering, as they stop a search.
- A ponder search that ends by itself (a book move, or all searched)
  keeps its move for a hit, and plays it at once then.

`ping`, `hint`, `bk` and `.` are answered at once while pondering.

Hits need a GUI that sends the opponent's move while Psion ponders, as
cutechess does. python-chess (and so lichess-bot) sends `easy` before
the move, so there Psion ponders but never gets a hit.

## Thinking output

With `post`, each new best line at the root is a line `ply score time
nodes pv`:

- `ply`: the iteration's depth, as the UCI front end reports it (`(step + 1) / 2`).
- `score`: centipawns for the side to move. A mate in `N` moves is
  `100000 + N`, being mated in `N` moves is `-100000 - N`.
- `time`: centiseconds since the search began.
- `nodes`: the search's nodes (`psion_game_nodes()`).
- `pv`: the line, in coordinate notation.

## Analysis

In analysis mode (`analyze`), Psion searches the position without a
limit and without the book, and sends only thinking output. A move,
`undo`, `new` or `setboard` stops the search, is carried out, and the
analysis starts again on the new position. A search that has searched
all it can ends, and the front end waits for the next command. `exit`
ends analysis mode.

## During a search

The search runs on the program's main thread; a second thread reads the
input (`adapter/input.cpp`, shared with the UCI front end). At each
poll of the search the front end reads the commands that have come in:

- `?` stops the search, and its move is played (not when analysing or
  pondering). `quit` ends the program.
- Commands that don't touch the game (`post`, `time`, `.`, ...) are
  done at once. `ping`, `hint` and `bk` are answered after the move (in analysis at
  once).
- Any other command (`force`, `new`, `result`, `undo`, a move while
  analysing, `exit`, ...) stops the search without playing its move. It
  is then carried out, with any commands after it, in order.
