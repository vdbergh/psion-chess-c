# The data in the 64 KB segment

Phase 7 (see [plan.md](plan.md)) moves the engine's data out of the
flat data segment (`psion_mem`) into C structures. This note is the
analysis that has to come first:
- what is in the segment;
- who reads and writes each part;
- which parts store addresses of other parts;
- which parts share memory;
- what code outside the engine depends on.

It ends with a first proposal for the structures and an order of work.
Status: first draft (2026-12-14), for review.

## How it was made

The engine is all C now (no lifted 8086 code runs: see plan.md), so
every access to the segment goes through the four accessors in
`machine/machine.h` (`psion_rb`, `psion_rw`, `psion_wb`, `psion_ww`).
`make datamap` builds the program with them reporting to a tracer
(`-DPSION_ACCESS_SITES`, `adapter/tracer.c`, in `build-datamap`), which
records, for each access:
- the address and the size (byte or word);
- the call site (the return address, attributed to a C function with
  `addr2line`; static inline helpers count as their own function);
- for a write, the smallest and largest value written;
- for a read, the last write to that byte (its call site, or "initial"
  for the value from the start-up image): the flow of each value from a
  writer to a reader.

The run was the UCI session of the segment comparison (29 positions in
one session, `go depth 6`: takebacks, new games, set-ups from FENs,
promotions, game ends, an illegal position, book moves), followed by
searches under Psion's own time management, a ponder with ponderhit, a
`go movetime` and a `go infinite` with `stop`. It made 17,137 different
bytes of the segment be read or written, from 1,121 call sites.

`tools/datamap.py` runs the session (`record`) and reads the trace:
- `report`: the counts below, the constants, a map by page, and the
  sharing check (an address whose writer-to-reader graph falls apart
  into separate groups holds more than one thing);
- `detail LO..HI`: per address, its writers and readers and the values
  written;
- `flows LO..HI`: which function's writes are read by which.

`make datamap` wrote the report to `build-datamap/report.txt`. The map,
its tracer and `tools/datamap.py` were retired in phase 8, with the
segment; they are in the git history (up to 6bc261c for the tracer,
9997c77 for the tool).

Of the 17,137 bytes:
- 8,468 are only read, never written while Psion runs: constants;
- 8,669 are written;
- 2,333 of the written ones are never read by the engine. They are bulk
  clears and table fills (cells the run never consulted), the display's
  buffers, and words only the adapter reads.

## The map

Offsets in the data segment. "Writers" and "readers" are the engine's C
files (the functions are in the sections below). "Adapter" marks parts
the code outside the engine reads directly.

| Range | Size | What | Writers | Readers |
|---|---|---|---|---|
| `0352`..`0357` | 6 | display state: the cursor (`0352`), flags | game, display | game |
| `0358`..`0367` | 16 | the piece letters for set-up and promotion | constant | game |
| `039B`..`03DA` | 64 | the text line (display buffer) | display | none |
| `03DC`..`03DD` | 2 | the end mark of the sub-search's list | constant | search |
| `03E0`..`0407` | 40 | the sub-search's sorted list: 10 × (score, entry) | search | search |
| `0408`..`06FB` | | constant tables: the iterations' depth budgets (`0408`), the level times (`0417`), the attack-ray table (`055C`, 2 bytes per square difference), the file bits (`065C`), the key tables (`0682`..`06DD`), the rank and file properties (`06EC`), the slider steps (`0717`) | constant | many |
| `06FC`..`06FF` | 4 | the move generator's scratch: a move to leave out, the saved SP | movegen | movegen |
| `0700`..`0709` | 10 | the evaluation's work words: the rook/queen score while scanning (`0700`), the two largest threats and where (`0702`..`0706`), more (`0708`) | evaluation | evaluation |
| `072E`..`073D` | 16 | the start position's back ranks | constant | board |
| `073E`..`07FD` | 192 | the piece kinds: per code AND `B8h`, 8 bytes (evaluation handler, generation handler, flags, value table) | constant | board |
| `0744`..`093x` | | the value and square tables the set-up builds from (`0744`, `082E`, `084C`, `0876`..`0950`) | constant | setup, tables, kings, pawns, makemove |
| `095C`..`263F` | 7,396 | the opening book (a tree of move words) | constant | book |
| `2640`..`2643` | 4 | the book's choice and the list end | book | book |
| `4038`..`47CD` | | Psion's texts and key letters (from `Chess7.ovl`) | constant | game, adapter |
| `5A00`..`5A40` | 65 | the game's board: 8×8 bytes, a8 first, `FFh` after it | board, game, helpers | board, game |
| `5A42`..`5A4B` | 10 | the balance (`5A42`), the piece lists' ends (`5A44`, `5A46`) and heads without the pawns (`5A48`, `5A4A`) | board, makemove | many |
| `5A4C` | 2 | scratch, shared (see "Shared memory") | escape, repeat | escape, repeat |
| `5A50`..`5A61` | 18 | the pawns' file masks, per rank and side (`5A52`..`5A5F`), the pawn structure's result (`5A60`), the last file bit (`5A61`) | attacks, board, evalend | evalend, tables |
| `5A62`..`5A65` | 4 | set-up results read by make | setup, tables | makemove |
| `5A66`..`5A68` | 3 | the iteration's step (`5A67`), its sorted plies (`5A66`), a ply counter (`5A68`) | search, schedule, ply | search; adapter |
| `5A6A`..`5A73` | 10 | the game loop's mode (`5A6A`), Psion's search on (`5A6B`), time up (`5A6D`), the last move (`5A6E`, 4 bytes), the side to move and the phase (`5A72`), the plies since the last irreversible move (`5A73`) | game, search, helpers | many; adapter |
| `5A74`..`5A7E` | | the takeback's end (`5A74`), the last score (`5A76`), the time targets (`5A78`, `5A7A`), the time of the search (`5A7C`) | game, schedule, search | game, schedule; adapter |
| `5A80`..`5A85` | 6 | a move entry for the game loop (takeback, set-up), `5A84` a typed move | game, attacked | game, helpers |
| `5A92`..`5AB9` | 40 | the per-ply routines: a code address per ply | ply | search |
| `5ABA`..`5AFF` | 70 | the guard rows above the search board: `FFFF` | game (start) | movegen, evaluation, escape |
| `5B00`..`5BFF` | 256 | the search board: 0x88, a word per square (the piece's code; its slot in the piece list), the right half `FFFF` | board, makemove, escape | many; adapter |
| `5C00`..`5C45` | 70 | the guard rows below the board: `FFFF` | game (start) | movegen, evaluation |
| `5C80`..`5D7F` | 256 | the sliders' attack table (0x88: white's at `+180h` from the square, black's at `+190h`, x-rays in the odd bytes) | sliders, evalend, board | evalend, exchanges |
| `5DDE`..`607F` | | the attack counts: pawn captures (`5DDE`, `5F9E`), steps (`5E03`, `5F83`), knights (`5E24`, `5FA4`), white then black, each at base + square | attacks, board | attacked, escape, evalend, movegen |
| `6100`..`66FF` | 1,536 | the evaluation's square tables, 0x88, built before each search: the pieces (`6100`, `6300`, `6400`, `6500`), the squares (`6200`, `62E0`), the kings (`6600`) | tables, kings, pawns, setup | makemove, board, setup |
| `6700`..`67FF` | 256 | the piece lists: white's slots `6700`..`671E`, black's `6780`..`679E`; per slot 4 words at `+0`, `+20h`, `+40h`, `+60h` (see below) | board, makemove | many |
| `6800`..`69FF` | 512 | the square properties by rank and file | helpers (start) | evalend |
| `6A00`..`6CFF` | 768 | the pawn tables by a byte of file bits | pawns | evalend |
| `6D00`..`6DFF` | 256 | whether a byte is a square of the 0x88 board | helpers (start) | evalend |
| `6E00`..`6FF7` | 504 | the root moves' table: 42 × 12 bytes (the move, its line) | search, rootlist | rootlist; adapter |
| `6FFE`..`7027` | | the killers: a move per ply at `6FFE` + ply (the line of the last iteration is copied over them at `7002`) | lines, ply, rootlist | search |
| `704A`..`7063` | | the bounds: a word per ply at `704A` + ply (shared, see below) | search, ply | search, evalend, plies; adapter (`704C`) |
| `7076`..`708F` | 26 | the ply (`7076`, times 2) and the base of each ply's move list (`7078` + ply) | search, movegen, game | movegen, search; adapter |
| `7090`..`7123` | | the lines: 9 words per ply at `7090` + 9 × ply (`70A2` the root's, `70B4` the current) | lines, search | search, rootlist, display |
| `7136`..`715F` | | the analysis display: the window (`713A`), the time before a ponderhit (`713C`), the clock on (`713F`), a chosen square (`7144`), the phase (`714A`), the extension budget (`714C`), the random number (`714E`), the line shown (`7150`..`7161`) | many | many; adapter |
| `71A3` | 1 | the text line in use | display | game |
| `7216`..`7255` | 64 | the game's start position (8×8 bytes) | helpers | game |
| `7256`..`7268` | | the game: its start ply and side (`7256`, `7258`), the analysis display on (`7259`), the level (`725A`), whose turn (`725B`), easy mode (`725E`), the ply (`7260`), two-player mode (`7262`), the history pointer (`7264`), the time per move and used (`7266`, `7268`) | game, helpers, schedule | many; adapter |
| `7272`..`7275` | 4 | the history's start mark (`7274`: `FFFF`) | helpers | makemove, repeat, book |
| `7276`..`7299`+ | | the history: a move word per ply, the game's, then the search's from `7264` on | game, makemove | game, makemove, repeat, book, rootlist |
| `7B00`..`7C33` | | the user's legal moves, down from `7C32` (4 bytes an entry) | movegen, game, evaluation | game, book |
| `7C34`..`7C37` | 4 | the hint (`7C34`) | game | none |
| `7C78`..`7E77` | 512 | Psion's move list kept for the next search, and its mark (`7E74`) | game | search |
| `8878`..`88FF` | | the book's path: the book move per depth (`887A` + 2 × depth, `8878` its start mark): 1604h above the history, compared with it | book | book |
| `8878`..`9073` | | the search's move lists, down from `9074` (4-byte entries, a list per ply) | movegen, search, evaluation, makemove | many |
| `9074`..`9077` | 4 | the top of the search's lists | game, movegen | book, rootlist |
| `9078`..`947F` | | the machine stack below the game loop's SP (`947C`): the move generator's helpers still use a word below SP | movegen, search | movegen |
| `9800`..`988B` | | start-up's stack | | |

Not touched in the run: `0000`..`0351`, `2644`..`4037`, `47CE`..`59FF`,
`6080`..`60FF` (but 29 bytes), `7124`..`7135`, `7300`..`7AFF`, `8000`..`8877` (the
deepest lists never got there), `9480`..`97FF` and `988C` on.

## The structures in detail

### The position

The position exists in three forms:
- **the game's board** (`5A00`): 8×8 bytes, a8 first, the piece codes;
- **the search board** (`5B00`): a 0x88 board of words, with guard
  rows;
- **the piece lists** (`6700`): per piece, its square and the code that
  handles it.

`setup_board()` (3407) builds the search board and the lists from the
game's board, at each search and after a set-up or takeback. Make and
unmake keep them up to date during the search; `psion_copy_board()`
(2953) copies the result back to the game's board.

**The search board.** A square's word is at `5B00 + row × 20h + file ×
2` (row 0 = rank 8). Its low byte is the piece's code; its high byte is
the low byte of the piece's slot address in its list (`00`..`1E` white,
`80`..`9E` black). The right half of each row holds `FFFF`, and so do
the rows around the board: `5ABA`..`5AFF` above and `5C00`..`5C45`
below. Lang fills `5ABA`..`5C45` with `FFFF` at the start of a game
(23B5), and 3407 then clears the 64 squares. Sliders, the king and the
move generator step off the board into these guards and stop on
`FFFF`.

So the search board is really `5ABA`..`5C45`: 140 words, of which 64
are squares.

**The squares as numbers.** Everywhere a square is the low byte of its
address in the search board (a8 = `00`, h1 = `EE`). Moves are
from-square << 8 | to-square, with flag bits `11h` in each byte
(`0x88`-style tests use `EEh` masks). Many tables are indexed by
"base + square", each table being shaped like the board: 0x88, rows of
`20h` bytes. This is the main thing to keep: the square byte is the
engine's square type, and the tables are 0x88 arrays.

**The piece lists.** A slot is the word address `S` (`6700`..`671E`
white, `6780`..`679E` black). Its four words are:

| Word | Contents | Values seen |
|---|---|---|
| `[S]` | the evaluation handler | code addresses `2989`..`2E3B` (white), `2989`..`2F7C` (black) |
| `[S+20h]` | the move generator's handler | code addresses `30DA`..`3325` |
| `[S+40h]` | the square | addresses `5B04`..`5BEE`, or `5ABA` for a captured piece |
| `[S+60h]` | flags | `0028`..`8328` |

`5A44`/`5A46` are the lists' ends (the last slot filled + `40h`, so
they point at the squares' words), and `5A48`/`5A4A` the heads without
the pawns. The king is in the top slot (`671E`, `679E`); `675E` and
`67DE` are thus the kings' squares, read directly by name. A captured
piece is not removed. Its handlers become `2989` (evaluation: nothing)
and `30DA` (generation: nothing), and its square `5ABA` (a guard word).

**The attack tables.** Built by 3407 and kept by make and unmake
(`attacks.c`). Base + square, two sets per side:
- counts by kind of attacker: pawn captures at `5DDE`/`5F9E`, steps
  (king and neighbours) at `5E03`/`5F83`, knights at `5E24`/`5FA4`;
- the sliders' table, written by the evaluation itself
  (`sliders.c`, `evalend.c`) at square + `180h`/`190h` (`5C80`.. ,
  white in the left half of each row, black in the right), x-rays in
  the odd bytes.

The exact bit layout of the counts is in `attacks.c` and `sliders.c`.

**The balance and the pawn masks.** `5A42` is the incremental
material and position score (`8000h` biased), kept by make from the
square tables at `6100`... `5A52`..`5A5F` are a byte of file bits per
rank and side.

### Constants

`0358`..`263B` holds 8,468 bytes that are only read: Lang's tables
(rays, steps, piece kinds, the value tables the set-up starts from,
the iterations' budgets, the levels' times) and the opening book. They
come from `Chess2.ovl` (`psion_engine/data.c`) and from the block of
`Chess7.ovl` at `4038` (`adapter/psion_data.c`).

Two of them are code addresses:
- the piece kinds' table at `073E`: the evaluation and generation
  handlers per kind;
- the key tables at `0682`..`06DD`: the handlers per key.

### The evaluation's tables

`6100`..`66FF`, 0x88 tables of words (`6100`, `6300`, `6400`, `6500`
the pieces, `6200`/`62E0` the squares, `6600` the kings). They are
rebuilt before every search by the set-up (`setup.c`, `tables.c`,
`kings.c`, `pawns.c`) for the game's phase. Make and `setup_board()`
read them for the balance.

The tables are built in passes: a first fill, then corrections, read
and added to. Their off-board halves are mostly unused.

`6800`..`6DFF` are built once, at the start of a game (28FC: the rank
and file properties `6800`/`6900`, the square test `6D00`), or before
each search (the pawn tables `6A00`..`6CFF` by a byte of file bits).

### The search

| Range | Structure |
|---|---|
| `5A92` + ply | the routine of each ply (a code address: `1633`, `175A`, `1778`, `1796`, `1821`, `186D`, `18DA`, `18FC`, `1919`, `1934`, `10DE`), set per iteration by 195B |
| `7076` | the ply, times 2 (a byte index into the per-ply words) |
| `7078` + ply | the base of each ply's move list (an address: `7C32` or `9074` for the root, then downwards) |
| `704A` + ply | the bound of each ply (`704C` the root's: minus the window's upper bound; `713A` its lower bound) |
| `6FFE` + ply | the killer of each ply |
| `7090` + 9 × ply | the line of each ply (9 words, ending in 0) |
| `6E00` | the root moves' table, 12 bytes each, 42 at most |
| `03E0` | the sub-search's sorted list (score, entry), ten at most |
| `0700`..`0709` | the evaluation's work words |
| `8878`..`9073` | the move lists: per ply, 4-byte entries {move, info} downwards from its base, ending in {0, 0} |

The search's frames and make's undo records are C arrays already
(`search.c`, `makemove.c`).

### The game

`7216` (the start position), `7256`..`7268` (the game's variables),
`7264`/`7276` (the history), `5A6A`..`5A80` (the loop's state), `714E`
(the random number), `7C32`/`7C34` (the user's legal moves and the
hint), `7C78`..`7E77` (Psion's list kept for the next search). See
`psion_engine/game.c`.

`7C78`..`7E77` is used when a search follows Psion's own move without a
user move in between (`7E74` not `FFFF`). In the adapter's sessions
the user's move (or a takeback) always comes first, and `7E74` is
`FFFF` again.

## Addresses stored as data

These are the parts that need more than a change of where the data
lives. Each stored address must become an index or a C pointer, and
every place that computes with it must change at the same time.

| Where | What it holds | Points into |
|---|---|---|
| `[slot+40h]` (`6740`.., `67C0`..) | a piece's square | the search board (`5Bxx`, `5ABA`) |
| `5A44`..`5A4A` | the lists' ends and heads | the piece lists (`67xx`) |
| search board, high byte | a piece's slot (its low byte) | the piece lists |
| `[slot]`, `[slot+20h]` | handlers | code (`29xx`, `2Exx`, `2Fxx`, `30xx`..`33xx`) |
| `073E` table (constant) | handlers per kind | code |
| `0682`..`06DD` (constant) | key handlers | code |
| `5A92` + ply | per-ply routines | code |
| `7078` + ply | list bases | the move lists (`7Bxx`..`9074`) |
| `03E2` + 4k | a move's entry | the move lists |
| `7264` | the history's end | the history (`7276`..) |
| `2642` | the list's end, for the book | the move lists |
| `0704` | the square of the largest threat (a full address, `5Bxx`) | the search board |
| `5A4C` | the king's square (in 206B) | the search board |
| `06FE` | the saved SP | the machine stack |
| `5A74` | where a takeback stops | the history |

Code addresses are the easy kind: they select a routine, and C can use
an enum or a function pointer. Lang never computes with them. The
board, list and history addresses are computed with, for example:
- `slot + 40h` for the square;
- `square & EEh` plus a table's base;
- `list - 4` for the next entry;
- `at + 1604h` to get from the history to the book's path.

These offsets tie the structures to each other's positions.

## Fixed offsets between structures

The layout itself carries meaning in these places. They have to become
explicit before the parts can be separated:

- **The guard rows** around the search board (`5ABA`..`5AFF`,
  `5C00`..`5C45`) and the `FFFF` right halves: off-board steps rely on
  reading them.
- **The piece list's four words** at `+0`, `+20h`, `+40h`, `+60h` of a
  slot, and the slot's low byte kept on the board.
- **The attack tables** at fixed distances from the board: a square's
  attack count is `[square + 5E03]` etc., and the sliders use `[bx +
  180h]`/`[bx + 190h]` with `bx` the square's board address.
- **The history and the book's path**: `887A` = `7276` + `1604h`, and
  the book compares `[at]` with `[at + 1604h]`. Its start marks are
  `7274` and `8878`.
- **Per-ply arrays** all indexed by `7076` (ply × 2): `5A92`, `6FFE`,
  `704A`, `7078` + ply, and `7090` + 9 × ply.
- **The move lists**: entries of 4 bytes, read downwards from a base,
  each list starting where the previous ended (`7078` + ply + 2). The
  sub-search writes its best ten back on top of the list.
- **The root list at `9074`** and the copy at `7C78`: the driver copies
  `1FCh` bytes from below a list's end.

## Shared memory

The sharing check finds these addresses used for unrelated things at
different times:

- **`7050`..`7063`**: three uses.
  - Before a search, the set-up's counts: the minor pieces (`7050`), the
    balance (`7052`), the style (`7054`), the last minor piece's square
    (`7056`), the pawns and the kinds (`7058`, `7059`). They are read only
    by the set-up and the table builders.
  - During the search, the per-ply bounds (`704A` + ply, the root's at
    `704C`): from the 3rd ply on they overwrite the counts. The evaluation reads them as bounds
    (through `bound_at`).
  - Between searches, in set-up mode, the colour being set up and
    whether the board was changed (`7054`, `7055`).
- **`5A4C`**: the king's square during the test for a reply to check
  (206B), and the parity of the repetition test (41BC). In Lang's code
  also make's and unmake's return address.
- **`7002`..`700B`**: the killers of plies 2 to 6 and the copy of the
  last iteration's line (1192). This is deliberate: the line's moves
  become the killers, tried first in the next iteration (see psion-uci's
  search-internals.md, "Move ordering").
- **`8878`..`88FF`**: the book's path (written before the search, by
  4249) and the deepest move lists (during the search).
- **`7276`..**: the history holds the game's moves up to `7264` and
  then the search's moves. This is one array: the search's part is
  rewritten at every ply.
- **`03E0`..`0407`**: the sorted list's words hold (score, entry), and
  then the move words written back in place.

## What the adapter reads

Outside the engine, the adapter depends on these:

| Address | Who | Why |
|---|---|---|
| `5B00`..`5BFF` (writes of 0) | `nodes.cpp` | the node count: two writes of `0000` to the search board are a node (make lifts a piece, unmake clears a square) |
| `7150`..`7161` (writes) | `nodes.cpp` | the line Psion shows: the analysis (`info ... pv`) |
| `5A67` | `nodes.cpp`, `uci.cpp` | the iteration counter |
| `7076` | `nodes.cpp` | the ply (seldepth) |
| `713A`, `704C` | `nodes.cpp` | the root window (fail low and high) |
| `5A6E` | `nodes.cpp` | the root move being searched |
| `5A78`, `5A7A`, `5A7C` | `nodes.cpp`, `uci.cpp` | Psion's time targets (replaced by the adapter's) and the time of the search |
| `713C` | `uci.cpp` | the time before a ponderhit |
| `714E` | `uci.cpp` | the random number (the waiting time is added) |
| `725A`, `725E`, `7260`, `7262`, `7054` | `uci.cpp` | the level, easy mode, the ply, two-player mode, set-up colour |
| `5B00` (read) | `uci.cpp` | the board, to check the position after a set-up |
| `5A6D`, `7262` (written) | `uci.cpp`, `game.c` | MOVE-NOW for a search that does not poll |
| `4038`..`47CD` | `psion_io.c` | Psion's messages |

The analysis (`nodes.cpp`) worked through the machine model's write
watch (`-DPSION_WATCH`, every write to `5A67`..`7161`), and depended on
the size and order of the writes: the node count is the number of
writes of `0000` to the board, so even `rep stosw` against a byte loop
matters (see `psion_engine/board.c`). Since step 2 below, the engine reports
these writes itself.

## A first proposal

Not a design yet: what the analysis suggests, to be discussed.

- **The square stays a byte**, the 0x88 board offset (a8 = `00`, h1 =
  `EE`). Tables keep the 0x88 shape: an index `square` or `square / 2`.
- **The search board** becomes `uint16_t board[...]` covering the guard
  rows (`5ABA`..`5C45`), with an index offset, so that off-board steps
  still meet `FFFF`. A captured piece's square becomes a named guard
  index.
- **The piece lists** become per side an array of 16 slots, `struct
  slot { uint8_t eval, gen; uint8_t square; uint16_t flags; }`. The
  handlers become enums, which the evaluation and the generator
  already switch on. The board's high byte stays the slot's index (it
  is the slot's low address byte now: the same number, if slots are
  numbered as Lang's).
- **The attack tables** become arrays indexed by square, one per
  table, instead of offsets from the board.
- **Per-ply data** becomes arrays indexed by the ply: routines (an
  enum), list bases (indices into one move-entry array), bounds,
  killers, lines. Then the shared block at `7050` separates into the
  bounds array and a struct of the set-up's counts. The set-up mode's
  `7054` becomes the game's own variable. The killers' overlap with the
  root line copy (`7002`) should be kept as an explicit copy into the
  killers.
- **The move lists** become one array of `struct entry { uint16_t
  move, info; }` with the plies' bases as indices; the root's two
  places (`7C32` for the user's moves, `9074` for the search) become
  two bases in it, and the copy at `7C78` an explicit saved list.
- **The history and the book's path** become two arrays indexed by the
  ply, the `+1604h` link explicit.
- **The game's variables, the search's scalars, the display state**
  become structs: `struct game`, `struct search`, `struct display`.
- **Constants** become `static const` arrays, generated as `data.c` is
  (or read from it), with the code addresses in them turned into
  enums.
- **The adapter's view** gets an interface instead of the write watch:
  calls for a make and an unmake (the node count), a new line shown, a
  new iteration, the ply, the window, the root move, the time targets;
  and getters for the board, the ply, the level and the modes.

## Order of work

**Typed views first.** A structure need not leave the segment to get
its type: it can first become a typed view onto its place in
`psion_mem`. Some examples:
- `struct pieces { uint16_t eval[16], gen[16], square[16], flags[16]; }`
  at `6700` (white) and `6780` (black), which is exactly the slot
  layout;
- `uint16_t *bound` at `704A`;
- `struct entry { uint16_t move, info; }` over the move lists.

The code then reads and writes names and types, while the memory, and
with it the segment comparison and `handdiff`, stays the same: nothing
is written back. Moving a structure out of the segment is a later and
smaller step: its view points to a C object instead. Conditions:
- **little-endian hosts:** x86 and ARM, and the Windows build (until
  phase 8, step 5: since then any byte order, see plan.md);
- **alignment and aliasing:** `psion_mem` 2-byte aligned, and the word
  views through a `may_alias` type, since reading a byte array through
  `uint16_t *` breaks C's aliasing rule otherwise;
- **the hooks.** Access through a view does not go through the
  accessors, so neither the analysis's write watch, nor the access hook
  (the per-call check, the harness's input check), nor the map's tracer
  sees it. The analysis matters most: its node count is the writes of
  zero to the search board. So the adapter's interface comes before any
  view of the watched area (`5A67`..`7161`, the board among it). For
  the rest, the per-call check sees less, and the segment comparison
  and `handdiff` remain.

The steps:

1. **Constants.** *Done* (2026-12-14): Lang's tables and the book are
   read from `psion_engine/data.c` (`data8()`, `data16()` in
   `psion_engine/psion_vars.h`) instead of from the segment. (Since
   phase 45 they are named arrays, `data.h`.) The map's
   tracer finds 127 bytes of constants still read from the segment
   (8,468 before): the key tables and letters of Psion's interface
   (`0360`..`0367`, `0682`..`06CD`, `06DE`..`06EA`, `4038`..), the
   sub-search list's end mark (`03DC`), and the end marks of the game's
   board and history (`5A40`, `7272`, `7C32`). Those go with their
   structures.
2. **The adapter's interface.** *Done* (2026-12-14): the engine reports
   what the analysis follows (`struct psion_analysis`,
   `psion_engine/analysis.c`: the iteration, the window, the ply with the
   move made last, the line shown, the time targets and the time of the
   search, which the adapter may replace), and counts the writes of 0 to
   the search board itself (in the accessors, until the board is a
   structure). The adapter's reads and writes go through getters and
   setters (`psion_game_level()` and the like). The write watch is gone.
   The adapter's only direct use of the segment left is the validation's
   dump of it (`PSION_DUMPS`), and the harness's comparisons with
   psion-uci's memory, which are about the segment itself.
3. **Typed views**, structure by structure, in the order below; each
   checked by the segment comparison, `handdiff` and `make validate`:
   the display state and the game's variables; the search's per-ply
   data and scalars (the block at `7050` becomes two views: the bounds
   and the set-up's counts, which share memory as in Lang's code); the
   evaluation's tables; the move lists and the history; the position
   (the search board, the piece lists, the attack tables, the balance
   and the masks).

   Done so far (2026-12-14):
   - the game's variables (`7256`..`7269`: `struct game_vars`, `GAME`);
   - the search's per-ply arrays, indexed by the ply counter (`PLY2`,
     `7076`): the routines (`PLY_ROUTINE`, `5A92`), the killers
     (`KILLER`, `6FFE`), the bounds (`BOUND`, `704A`), the move lists'
     bases (`LIST_BASE`, `7076`: its element 0 is the counter) and the
     lines (`LINE`, `7090`, 9 words each). Where Lang's code passes one
     of their addresses in a register (the bound at `704C` + ply in BX
     after the evaluation, the next base's address on the move
     generator's stack), the address stays, until those interfaces are
     plain C.
   - the state of the search and the game loop (`5A62`..`5A85`: `struct
     state`, `STATE`): the step, the modes, the move made last and its
     check flags, the side to move, the time targets and the time of
     the search, the game loop's move entry. A byte of a word field, or
     two byte fields written as one word, are still read or written
     with the accessors (8 places).
   - the variables at `7136`..`7161` (`struct vars7136`, `VARS`): the
     window's lower end, the time before a ponderhit, the clock on, the
     chosen square, the phase, the depth budget, the random number and
     the line shown;
   - the set-up's counts at `7050`..`7059` (`struct counts`, `COUNTS`),
     a second view of bytes that also hold the bounds (`BOUND`), as in
     Lang's code. Accesses of another size than the field's stay with
     the accessors (9 places).
   - the evaluation's tables (`6100`..`66FF`, `6800`..`6DFF`): a byte
     view (`EVAL_TABLES`, with `eval8()`, `eval16()` and their setters),
     still addressed by Lang's addresses: the 42 lines that reach them
     (found with the map's tracer, each touching nothing else).
   - the history (`7272`..`7AFF`): a byte view the same way (`HISTORY`,
     `hist16()` ...), 20 lines.
   - the move entries (`struct entry`, `ENTRY`): 4 bytes, the move (its
     to- and from-square) and its info word (the piece taken, the
     flags), read through a view at the entry's address, which the
     engine still passes around: the lists (the user's from `7C32`
     down, the search's from `9074` down, the one kept at `7C78`), the
     move made last (`5A6E`) and the game loop's (`5A80`); 52 places.
     (The game loop's `enum entry`, its labels, became `enum label`.)
   - the position (step 1 of "The position: a design for review"
     below): the board (`CELL`, a cell per square: the piece and its
     slot's byte), the piece lists (`PIECES`: per side four arrays of 16
     words), the attack counts (`ATTACKS`, by the attacked square), the
     sliders' attacks (`RAYS`) and the position's variables (`POSV`,
     `5A42`..`5A61`: the balance, the lists' first slots and heads,
     `5A4C`, the pawns' masks). The move generator, the sliders, the
     evaluation's walk, the attack updates and the check replies compute
     with squares and slot numbers; the rest (makemove, the set-up, the
     tables, the end of the evaluation, the per-ply routines) still
     computes Lang's addresses and reaches the position through
     `pos8()`, `pos16()` and their setters, which fault on an address
     outside it. Found with the tracer (both the map's session and the
     handcheck positions): no accessor call reaches the position any
     more.

   The views are in
   `psion_engine/psion_vars.h`, with a compile-time check of each field's
   offset; `psion_engine/views.c` lists their ranges for the per-call check;
   `tools/viewconv.py` (in the git history up to 9997c77) rewrote the
   accessors' calls on a structure's fields as accesses through its
   view.
   Before a view's range can leave the segment, nothing may reach it
   but its view: no accessor call (`get16()` ...) may reach it. The
   tracer checks this over four sessions: the map's, the handcheck
   positions, the integration tests and the deterministic check
   (`$PSION_DATAMAP_APPEND` adds each process's sites to one trace).
   Done (2026-12-14): the accesses of another size than a field's, the
   move lists filled and walked by address and the book's path go
   through address helpers per region (`ml8()` ... for `7B00`..`9077`,
   `var8()` ... for the scalars, `view16()` for an entry in either),
   which fault on an address outside their region.
4. **Out of the segment**: each view's storage becomes a C object.
   The plan:
   - **Where depends on the build.** The builds compared with Lang's
     code (`PSION_ACCESS`: the harness of `make validate` and
     `handdiff`, the handcheck) keep the structures in the segment,
     where the lifted code sees them. The UCI program has them in C
     objects: one byte array per region (the position's variables,
     the state, the per-ply routines, the board with the attack
     tables, the evaluation's tables, the piece lists, the search's
     variables `6FFE`..`7161`, the game, the history, the move lists),
     laid out as Lang's, so that the views and the address helpers
     only change their base.
   - **Load and store.** The objects are filled from the start-up
     image when it is loaded; for the validation's dumps they are
     written back into the segment at their old places.
   - **A net.** In the UCI program an accessor call that reaches a
     region that has moved is a fault, not a stale read.
   - The deterministic check (the UCI program's dumps, makes and
     output) then compares the program with the objects against the
     one before.
   The memory shared by unrelated uses separates after this.

   *Done* (2026-12-14), for all the views' regions: `psion_place()`
   (`psion_engine/psion_vars.h`) maps Lang's address to the segment or to
   the objects (`psion_engine/views.c`: `psion_views_load()` after the
   image is loaded, `psion_views_store()` before a dump), and the
   machine's accessors fault on the old places (`psion_moved`). The
   deterministic check gives identical output, makes and dumps; the
   program is no slower. Then the rest of the engine's data
   (2026-12-14): the game's board and start position, the root moves'
   table, the search's scratch (`03DC`..`0407`, `06FC`..`0709`), the
   book's choice (`2640`) and the display's state, reached through
   `mem8()` and its kin (`psion_place()`). Left in the segment:
   Psion's interface data, which its start-up patches into the image
   (the piece letters, the key tables at `0682`, the texts at `4038`),
   the constant tables the engine still reads with the accessors
   (`0834`..`0875`), and the game loop's simulated stack (`9468`..).

   **The shared memory separated** (2026-12-14), in the UCI program
   (the compared builds keep Lang's sharing, which his code has):
   - the bounds (`704A`..`7075`, `BOUND`, `bound16()`) have an object
     of their own, apart from the set-up's counts at `7050`..`7059`
     (`COUNTS`). Each reader of a count reads what its own use wrote
     (the set-up before the table builders, set-up mode, the
     takeback's replay), never a bound. A dump of the segment shows the
     bounds there; Lang's shows whichever was written last, so the
     deterministic check leaves `7050`..`7063` out of the comparison.
   - the book's path (`8878`..`88B7`, `book_path_at()`) has an object of
     its own: each call of the book writes its start mark and each
     depth's move before reading them. Stored over the lists, the dumps
     are as Lang's.
   - the copy of the last iteration's line into the killers of plies 2
     to 6 (`7002`) is written as that (`KILLER(4 + 2k)`), which it is
     in Lang's code too.
   Left shared: `5A4C` (two scratch words of their own routines, a
   union in `POSV`).

## The position: a design for review

A draft (2026-12-14) to be reviewed before any code. The position is the last
group of structures, and it is different from the others. Its parts
hold addresses of each other (a slot holds its square's address, a
square holds its slot's low address byte), and the code computes with
those addresses in registers (a step is `bx + 2`, an attack count is
`[bx + 5E03]`). A byte view at Lang's addresses would leave all of
that as it is. So the position gets index-based types: the code
computes with squares and slot numbers, and the types say where those
live.

### What it is now

| Part | Where | Shape |
|---|---|---|
| the search board | `5ABA`..`5C45` (64 squares in `5B00`..`5BEF`) | 0x88 words, rows of `20h` bytes: the piece code (low byte), the slot's low address byte (high byte); `FFFF` off the board |
| the piece lists | `6700`..`679F` | per side 16 slots (`6700` white, `6780` black), 4 words a slot at `+0`, `+20h`, `+40h`, `+60h`: evaluation handler, generation handler, the square's address, flags |
| the lists' ends and heads | `5A44`..`5A4B` | addresses of slots' square words |
| the attack counts | `5DDE`..`607F` | per side a 0x88 byte table: white at `5E00` + square, black at `5F80` + square. The even byte counts pawns (`40h` each) and knights (1 each); the odd byte the king's and the other steps (`C0h`/`40h`) |
| the sliders' attacks | `5C80`..`5D7F` | per side at `5C80`/`5C90` + square (white the left half of a row, black the right): the first piece met (even byte), x-rays (odd byte) |
| the balance | `5A42` | word, `8000h` biased |
| the pawn masks | `5A50`..`5A61` | a byte of file bits per rank and side; the last file bit |
| the kings' squares | `675E`, `67DE` | the top slots' square words, read by name |
| other squares stored | `0704` (the largest threat), `5A4C` (the king, in 206B) | full board addresses |

The attack tables' "bases" in the code (`5DDE`, `5E03`, `5E24`,
`5F83`, ...) are these two tables with the offset of the attacked
square folded in: a knight on `s` adds 1 at `5E24 + s - 48h`, which
is `5E00` + its target `s - 24h`. Written as target
squares, they are one table per side (this is the "open question"
below, answered by `attacks.c`).

### Proposed types

**The square stays Lang's byte**: `typedef uint8_t square;`, row ×
`20h` + file × 2 (a8 = `00`, h1 = `EE`). Moves, the history, the
lists and all 0x88 tables already use it, and its bit 0 and bit 4 carry
meaning (a capture in a move; black's pawn masks). Renumbering to
0..63 or 0..127 would touch every table and every move word, and is
not needed to leave the segment. It can come later, as its own step.

The board's guard rows reach `46h` bytes before a8 and `46h` after
the last row; so arrays indexed by square get a fixed offset, with the
guards inside the array:

```c
#define GUARD 0x46                      /* bytes before a8 */
struct cell { uint8_t piece; uint8_t slot; };   /* slot: Lang's byte */
struct position {
    struct cell board[(GUARD + 0x100 + 0x46) / 2];  /* 5ABA..5C45 */
    struct slot { uint16_t eval, gen;    /* the handlers (enums later) */
                  int16_t at;            /* the square + GUARD, 0 if captured */
                  uint16_t flags; } slots[2][16];
    uint8_t end[2], head[2];             /* slot numbers (5A44..5A4A) */
    struct att { uint8_t near, steps; } attacks[2][...];   /* 5E00, 5F80 */
    struct ray { uint8_t first, xray; } rays[...];         /* 5C80 */
    uint16_t balance;                    /* 5A42 */
    uint8_t pawn_files[16], last_file;   /* 5A50.., 5A61 */
};
#define CELL(sq)   (POS->board[((sq) + GUARD) / 2])
```

and helpers that say what the code means: `CELL(sq)`,
`SLOT(side, n)`, `KING_SQ(side)`, `ATTACKS(side, sq)`,
`RAYS(side, sq)`. A step is `sq + 2`, not `bx + 2`.

A captured piece's square is now `5ABA`, the first guard word: reading
the board there gives `FFFF`. In index form that is `at = 0`, the
first cell, which is a guard: the same behaviour without a special
case.

The slot's byte on the board (`00`..`1E`, `80`..`9E`) stays as it is,
and `SLOT_OF(byte)` gives the side (bit 7) and the number (bits 1..4).
The lists' ends and heads become slot numbers.

The handlers in the slots are code addresses. They stay numbers in this
step (the code switches on them already), and become enums when the
evaluation and the generator are plain C calls rather than threaded
code.

### How it would be done

Two steps, as for the other structures:

1. **Index-based views**, still at Lang's addresses: `struct position`
   as above is a view on the segment (with `may_alias` and offset
   checks, like the others), and the code moves from addresses in
   registers to squares and slot numbers, file by file: movegen,
   sliders, evaluate/evalend, attacks/attacked, escape, makemove,
   board/setup, tables/kings/pawns. The memory is unchanged, so the
   deterministic check (all dumps, makes and info lines identical)
   covers each file. About 300 accesses, in 15 files.
2. **Out of the segment**: the view becomes a C object, with the other
   structures (the order of work's step 4).

The places that need care (each is a register value with two
meanings in Lang's code):
- `(bx - d) & FF00h | fsq`: the slider generator keeps the high byte
  of the address (movegen.c); with squares it is simply `fsq`.
- the square word read as a byte at an odd address (the slot byte);
- `0704` and `5A4C`: full addresses stored, to become squares;
- the guard rows written by the attack updates near the edges (they
  must stay inside the arrays: to be measured with the tracer);
- `5A44`/`5A46` used as loop ends over the square words (`slot + 40h`);
- the adapter's check of the board after a set-up (`5B00`), which
  becomes a getter.

### What step 1 found (2026-12-14)

Done as above, with the answers recommended below; the views give an
identical segment, makes and output.

- The attack tables are one table per side by the attacked square, as
  expected; and taking a king off its square also clears the sliders'
  entry of that square (`5E03 + s - 183h` is `5C80 + s`).
- The position is one range, `5ABA`..`60FF`, not three: a captured
  piece's square is `5ABA`, and the exchanges at the end of the
  evaluation read and clear its "attacks" at `5ABA + 180h`/`190h`
  (`5C3A`, `5C4A`: between the guard rows and the sliders' table; the
  first is a guard word, which this sets to 0). A C object for the
  position must keep that: the guard rows, the gap and the tables in
  one array, or the captured square's entries mapped to a spare.
- `6080`..`60FF` (the open question below): the attack updates of
  pieces near the edge, through the guard bytes of the tables.
- After a king is captured, the walks run past the end of a list into
  the next words (`at_word()` reads on as Lang's).
- makemove's undo records and Lang's registers (checked against his
  code at each call) hold board and list addresses; those stay until
  the register checks go.

### Step 3 of phase 8 (2026-12-15)

The code beyond the views (make, the set-up, the evaluation's end, the
per-ply test) computes with squares and slot numbers too, now that it
is no longer checked against Lang's registers at each call (see
[plan.md](plan.md), phase 8). Two findings:

- the work list's table in the rows at `077E` is `180h` or `190h` from
  the board: the sliders' tables (`RAYS`), not the attack counts;
- the pinned slider's walk keeps Lang's 16-bit step, whose high byte
  can carry over from the step before, so a step such as `00E0h` goes
  `E0h` forward: it is kept (`square_add()`, `board_byte()`).

### Questions for the review

1. Keep Lang's square byte as the square type for now (recommended),
   or renumber now?
2. One `struct position` for all its parts (recommended: they are
   always copied, set up and checked together), or separate structures?
3. The handlers stay numbers until the evaluation and the generator
   are plain calls: agreed?

## Open questions

- **The attack tables' exact layout:** answered by the views
  (`psion_engine/psion_vars.h`): per side a table by the attacked square at
  `5E00`/`5F80` (the even byte pawns, `40h` each, and knights; the odd
  byte the king's and other steps) and the sliders' at `5C80`/`5C90`
  (the first piece met, the x-rays). What the counts' bits mean to the
  exchanges is still only in `evalend.c`.
- **`[slot+60h]`**, the piece list's flags word: its bits are used by
  the attack test and the exchanges, not yet described.
- **The info word of a move-list entry**: its bits (capture, check,
  searched deeper, and the evaluation's flags) are spread over
  `plies.c`, `evalend.c` and `attacked.c`.
- **`6080`..`60FF`**: 29 bytes touched by the attack updates
  (attacks.c): black's tables' guard bytes, reached from squares near
  the edge (answered, see "What step 1 found").
- **The run's coverage.** Paths the run did not take (en passant,
  castling through check, underpromotion in the search, Psion's own
  levels in a long game) may touch bytes not in the map. The integration
  tests and a few self-play games under the tracer would widen it.
