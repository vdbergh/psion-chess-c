# Code map

What is in `Chess2.ovl`, and which part of it is the engine. Offsets are
in segment `0259` (as loaded by psion-uci), as in psion-uci's
`docs/search-internals.md`.

## How it was made

> `tools/codemap.py` and the coverage files named below are at the tag
> `port-tools`; `tools/extract.py` is still used (`make data`).

- `tools/extract.py` splits `Chess2.ovl` into its code segment (`0259`,
  image offset `0910`, `8D50` bytes) and data segment (`0B2E`, image
  offset `9B80`, `9680` bytes: the overlay loader moves it there, not to
  `9660` as the segment numbers suggest). It also lists the 60 relocations.
- `tools/x86.py` is an 8086 decoder written for this project. It is the
  lifter's front end too. It agrees with objdump on all 15,309
  instructions of a linear disassembly of the code segment, for both
  lengths and operands.
- `tools/codemap.py` traces the code recursively from `0000`, where the
  overlay loader jumps. A static trace misses the targets of indirect
  jumps and calls (31 sites: `call [di]` through the per-ply table, the
  evaluation's and move generator's `jmp ax`/`jmp di`, the interrupt
  handlers). For those it uses a coverage file: every executed address
  below the overlay area that the trace has not reached becomes another
  entry point, the lowest first, until all executed code is reached.
  That added 64 entry points.
- The coverage comes from psion-uci with `validation/coverage.patch`
  (applied to a separate clone in `ref/`, never to psion-uci itself). On
  the normal core it counts every instruction executed in segment
  `0259`, in total and while Psion thinks, and writes the counts to
  `$PSION_COV` at exit. `validation/coverage-search.txt` is a run with
  four searches of 2–4 s:
  - 1.a4 h5;
  - the Kiwipete-like middlegame from a FEN;
  - a pawn race with promotions (`8/5P2/8/8/8/2k5/p7/4K3 w`);
  - a mate in one.

  Psion executed 9,581 different instruction addresses.

`python3 tools/codemap.py --cov validation/coverage-search.txt --table`
prints the routine table: entry, region, instructions, executions in
total and while thinking, and the callers.

## The program's layout

`Chess2.ovl` is an MZ image with an overlay manager. The code before
`0259:0000` (image offset `0000`..`090F`, segment `01C8`) is the loader.
It sets `SS` = `DS` = `0B2E` and `SP` = `9860` (so the stack is in the
data segment), loads the overlays listed in its segment table and jumps
to `0259:0000`.

| Offsets | Contents |
|---|---|
| `0000`..`0367` | Start-up, the timer interrupt handler (`00E1`), runtime support (`0304`/`0328` look like setjmp/longjmp), the keyboard poll (`02D4`: `int 16h`, AH=1) and key read (`02C2`, through segment `08D4`) |
| `0368`..`350F` | Lang's engine: hand-written assembly |
| `3510`..`361A` | Stubs: small routines that save registers and call Psion's compiled code |
| `361B`..`43C9` | Lang's engine, continued (board setup, opening book, ...) |
| `43CA`..`73CF` | Psion's compiled code (C, with `push bp; sub sp,n; mov bp,sp` prologues) and its runtime library (e.g. a 32-bit division at `7319`) |
| `73D0`..`74BF` | The segment table (segment `07CE`), and the name `CHESS2.OVL` |
| `74C0`..`8D4F` | Other segments (`07DD`, `081A`, `08D4`, `0950`, `0961`). Under psion-uci, `74C0` onward holds other code at run time, apparently from the other overlays: what executed there is not what Chess2.ovl has there. |

Segment `08D4` (offsets `8430`..`8BEF` here) is called far from the
start-up code and the key read. Segments `12AF` and up (relative to the
image) lie beyond the data and are filled at run time.

Which part of `0000`..`0367` is Lang's and which is Psion's is not
clear. The port needs only the timer handler's call of the clock (`0B7B`
every 19 ticks), and that becomes a call from the host.

## The engine

From the coverage run (instructions executed while Psion thinks):

| Region | Routines | Instructions | Executed while thinking |
|---|---|---|---|
| Engine (`0368`..`350F`, `361B`..`43C9`) | 187 | 6,675 | 881.9M |
| Start-up area (timer handler, keyboard poll) | 22 | 330 | 6.2M |
| Stubs | 20 | 136 | 0.7M |
| Psion's compiled code | 88 | 3,561 | 1.2M |
| Overlay area | 9 | 492 | 3K |

So the search is almost entirely Lang's assembly, and the lifter has
about 6,700 instructions to translate. 68 of the 187 engine routines did
not run during a search: game handling such as set-up mode and takebacks.
They are lifted too, as far as the harness needs them (playing moves,
starting a search).

## The boundary: the engine's calls into Psion's code

The engine calls Psion's code only through the stubs, the keyboard
poll, and (from the timer interrupt) the clock display. Psion's compiled
code is reached from nowhere else in the engine. Calls made while Psion
thinks, in the coverage run:

| Stub | Calls | Called from | Executions while thinking | Probably |
|---|---|---|---|---|
| `35CD` | `02D4` (key waiting?), then `5B2C` if there is a key | `055C`, `0632`, `075C` | 704K (176,060 calls) | the keyboard poll of the search |
| `356E` | `5CC4` | `0BBE` (clock) | 17K | clock display |
| `3575` | `5CDA` | `0BB9` (clock) | 50 | clock display |
| `3583` | `4F21` | `07B3`, `07FE`, `080F`, `0909`, ... | 2,280 | display (saves all registers) |
| `359B` | `4489` | `049B`, `04E9`, `09D2`, ... | 315 | display |
| `35A4` | `44DB` | `048F` | 81 | display |
| `3550` | `5E50` | `0C92` | 112 | display |
| `355C` | `4E37` | `04E4` | 63 | display |
| `35F0` | `581F` | `09CC` | 63 | display |
| `3526` | `5EC2` | `0425`, `042F` | 56 | board display (`5EC2` reads the board at `50A3`) |

The others (`3510`, `3516`, `351D`, `3536`, `3542`, `3565`, `3594`,
`35AF`, `35C0`, `35C9`) were called only outside the search. For the
port, every stub becomes a host function. Most become no-ops. Only the
keyboard poll has an effect that the engine reads:

- `0632` (called by the move generation) and `055C` poll the keyboard
  through `35CD`. With a key waiting, `0861` translates it. In a search,
  the MOVE-NOW key (compared with `DS:403D`) sets `7262` = 0 and `5A6D` =
  1: "time up", the same flag the clock sets (`0BB0`). So the port's
  poll always says "no key", and the host stops a search by setting
  `5A6D`.
- The clock (`0B7B`) adds 1 to `5A7C` (the time of the search) each of
  Psion's seconds and sets `5A6D` at the time limit of a timed level.
  The port calls it from the host.

## Open questions

- Which stubs return a value that the engine uses. Stubs that do not
  restore AX (`3510`, `3516`, `351D`, `3526`, `3542`, `356E`, `3575`,
  `3594`, ...) may return something in AL.
- Whether Psion's compiled code writes engine data while Psion thinks.
  (Coverage shows only what runs, not what is written.) A write watch on
  the data segment, by code region, would settle this.
- (Answered in [harness.md](harness.md): the game loop from `23B5`
  plays the moves and starts the searches; the adapter enters it at
  `25D2` for a key and `2606` for a move.)

Since the code map was first written, `tools/codemap.py` also takes the
entries of the engine's tables of code addresses as entry points (see
[lifter.md](lifter.md)): with them, 7,055 engine instructions are
lifted instead of 6,645.
