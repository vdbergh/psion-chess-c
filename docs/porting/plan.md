# Plan

The approach: first translate the engine mechanically into C that is
exact by construction ("lifting"), check it against psion-uci, and only
then rewrite it into readable C, routine by routine, re-checking after
each step.

## What is ported

The engine is in `Chess2.ovl`, an MZ image (512-byte header, 60
relocations). Under psion-uci its code is at `0259:0000` (image offset
`0910`, 36 KB) and its data at `0B2E:0000` (image offset `9B80`, not `9660`
as the segment numbers suggest: the overlay loader moves it; 38 KB).
The code segment also holds Psion's user interface: the screen,
keyboard, speaker (ports `42`, `43`, `61`) and DOS calls (`int 21h`).
Only the engine is ported:

- the search (iterative deepening, alpha-beta with aspiration window,
  the selective plies, `5A92` per-ply routines),
- make and unmake (`1C5C`, `1FB8`), the move generation and the piece
  handlers (`6720`),
- the evaluation and exchange evaluation (`2974`),
- the opening book lookup (`3D29`) and its data,
- the setup at the start of a search, and the routine that plays a game
  move (so that piece indices are the same as in Psion, see "Piece
  indices after a FEN" in psion-uci's `search-internals.md`),
- the time management of the levels, as an option.

The clock interrupt (`1Ch`, handler `00E1`, Psion's second at `0B7B`)
is replaced by a call from the host. The keyboard check for MOVE-NOW
becomes a stop flag.

## Separation of the engine and the adapter

The source makes clear, by directory, which code comes from Richard
Lang's engine and which was written for this project:

- `engine/` (`psion_engine/` since phase 29; the phases before it say
  `engine/`) holds only code translated from Lang's engine: the lifted
  C, and later the readable rewrite of it. Each file says so in its
  header. Besides that code, the directory holds only the header that
  declares the engine's interface (`engine/psion_engine.h`). The engine
  is built as a library of its own (`libpsionengine.a`).
- `support/` (until phase 8 `machine/`, the model of the 8086 that the
  lifted code ran on: the registers, the flags and the memory) held
  what the engine used that is not Lang's: the parity of a byte and the
  node count. Since phase 28 both are in `engine/vars_position.h`.
- `adapter/` holds everything else that is compiled: the UCI front end,
  the image of Psion's data the engine is loaded from, and the host
  functions that replace the engine's calls into Psion's code (the
  keyboard poll, the messages).
- `tools/`, `tests/` and `validation/` are this project's own tools.
  The lifter in `tools/` writes `engine/`, but is not part of it.

The engine calls out only through the functions declared in
`engine/psion_engine.h` as host functions, which `adapter/` implements.
The adapter calls in only through the entry points declared there. The
two meet only when they are linked. Nothing in `engine/` includes a
header from `adapter/`, and the adapter reads the engine's data only
through the interface. This keeps the boundary exact, and lets the
engine's licence be stated separately from the rest, which is MIT
(see LICENSE).

The engine's data (tables and opening book) come from Chess2.ovl's data
segment. They are read from Psion's file at run time, after the SHA-256
check, and are not in the source.

## Phases

1. **Code map.** A recursive disassembler from the known entry points,
   which also follows the call tables (`5A92`, `6720`). It lists every
   routine reached, with its callers, and marks engine and interface
   code. Output: `docs/porting/code-map.md`. *Done*, apart from the open
   questions listed there: about 6,700 instructions of engine code, and
   a boundary of 20 stubs into Psion's code.
2. **Lifter.** `tools/lift.py`: a decoder for the 8086 instructions
   used, which emits C for the engine routines. The C works on a model
   of the machine: the registers, the flags (computed lazily), and a
   64 KB data segment, which also holds the stack. The stack has to be
   emulated exactly, because make and unmake keep undo data on it and
   store their return address at `5A4C`. A `ret` returns through a
   switch over the known return addresses. The data segment starts as
   a copy of Chess2.ovl's data, which is read at run time, not compiled
   in. *Done*: see [lifter.md](lifter.md). Six recorded searches (1.3M
   makes) replay exactly.
3. **Harness.** A small C driver that starts a game, plays moves with
   Psion's own routine, runs a search to a given iteration, and prints
   each line (iteration, nodes, score, PV) in the same form as
   psion-uci's `info` lines. *Done*, apart from the lines (which come
   with the UCI front end) and set-up mode: see [harness.md](harness.md).
   Lang's game loop runs in the lifted code, and the adapter drives it
   through stop points. Three self-play games (76 searches) recorded
   with psion-uci replay exactly.
4. **Validation.** `tests/compare.py` runs the same positions (given as
   moves from the start position) through psion-uci and through the
   port, and compares iteration by iteration. psion-uci's node count is
   the number of makes, which the port counts the same way. If the
   lines differ, a make-by-make trace locates the first difference: a
   tracing patch for psion-uci, kept in this repository under
   `validation/`, is applied to a separate checkout and never to
   psion-uci itself.
5. **UCI.** A UCI front end (time management, pondering, `go`
   variants), reusing psion-uci's `chess.cpp` but not DOSBox. *Done*:
   `./psion`, in C++ (the user's choice, so that psion-uci's logic and
   tests are reused), with psion-uci's behaviour less its options for
   the emulated PC. See [uci.md](../uci.md), with the validation
   (`make validate`).
6. **Refactoring.** Rewrite the lifted engine into readable C (structs
   for the board and piece list, named variables instead of data
   offsets), keeping the comparison exact after each step. At the end
   the machine model is gone. In two parts:
   - **6a, mechanical.** *In progress* (2026-12-13). The lifter
     recovers structure that both speed and the rewrite need:
     - each routine as a C function, with native calls and returns.
       *Done*: about 1.19 times as fast, validated
       (see [lifter.md](lifter.md));
     - each routine's inputs and outputs (registers and flags).
       *Done* (`tools/regsig.py`): 95 of the 207 routines are plain
       call/return routines and pass only what they touch. The others
       have comments that say why they are not, which includes all the
       hot ones. No measurable speed gain.
     - how each routine uses the stack (`tools/stackfx.py`).
       *Done*: see [stack.md](stack.md), with the six patterns, their
       C forms, and which must be converted together (make, unmake
       and the search's frames).
   - **6b, by hand.** Loops and conditions instead of `goto`s, names and
     types for the data, one routine at a time, each checked against
     its lifted version. *In progress* (2026-12-13), in the order of
     [stack.md](stack.md#order-for-phase-6b):
     - the move generator (`30B0`..`33D8`): *done*, `engine/movegen.c`.
     - the evaluation's handlers for the sliding pieces
       (`2E2E`..`30AF`): *done*, `engine/sliders.c`;
     - the end of the evaluation, the black king's handler
       (`2A3B`..`2CDD` with `2993`..`2A39` and `2CDE`..`2E2D`): *done*,
       `engine/evalend.c`. It covers king safety, the pinned pieces,
       the pawn structure, the exchanges and the score;
     - the start of the evaluation and its small handlers (`2974`,
       `2989`, `298C`): *done*, `engine/evaluate.c`. The whole
       evaluation is now C, and the threaded code a loop over the
       handlers;
     - the clean routines, starting with the hot ones: the updates of
       the attack tables (`1F16`, `1F4A`, `engine/attacks.c`) and the
       test whether a square is attacked (`1B1D`..`1B6F`,
       `engine/attacked.c`), and the test whether a side in check has a
       reply (`206B`..`223D`, `engine/escape.c`), and the bookkeeping of
       the root moves and their lines (`1166`..`1213`,
       `engine/rootlist.c`), and small helpers: the square conversions
       (`0D49`..`0D80`), the step to the next ply (`28D2`), the square
       tables (`28FC`) and the copies of the board (`2937`..`2956`),
       `engine/helpers.c`, and the time per move and the iterations'
       steps and windows (`0E84`, `0EB1`, `0F46`, `0FD8`,
       `engine/schedule.c`), and the killer moves and the lines (`15CE`,
       `15FF`, `163A`, `engine/lines.c`), and per-ply helpers: a new
       bound (`17BC`), the test after a move (`17F6`), the schedule of
       the plies (`195B`) and whether a killer or a move of the last
       line can be played (`1A51`), `engine/ply.c`, and the set-up of the
       evaluation's tables before a search (`361C`..`3678`,
       `377D`..`398E`, `engine/tables.c`; the tables around the castled
       kings, `3AC8`..`3C6F`, `engine/kings.c`; the tables for the
       pawns and the files, `3D55`..`3F76`, `3F9D`, `40EA`, `4148`,
       `engine/pawns.c`; the random numbers, the repetitions and a
       piece's origin for the book, `4186`..`4206`, `4373`,
       `engine/repeat.c`): *done*. That is all the clean routines of
       the engine (the list: `tools/regsig.py`; done ones are in
       `HANDWRITTEN` in `tools/lift.py`); those of the display and
       the keys (`036F`..`04AD`, `0822`, `0844`, `0CC6`, `22A0`,
       `266F`, `2706`) stay lifted.
     - make (`1C5C`) and unmake (`1FB8`), keeping Lang's stack layout
       exactly, so that the check of each call applies (see
       [stack.md](stack.md#order-for-phase-6b)): *done*,
       `engine/makemove.c`. The adapter's hook at make (`psion_trace`)
       is now called by the routine's wrapper, once per make. The
       per-ply routines that return normally (`1633`, `1821`, `186D`,
       `1895`, `18DA`, `18FC`, `1919`, `1934`, `engine/plies.c`):
       *done*; `175A`, `1778` and `1796` can leave into the search
       (`173B`), so they go with it. For the search, whose calls reach
       the clock and the keyboard, `make handdiff` compares whole
       recorded searches make by make (all of memory and the
       registers), the hand-written code against the lifted. The
       sub-search (`0D92`), the iteration's search (`1267`, the move
       loop `1244`..`15CB`) and the driver (`0FFD`..`1165`),
       `engine/search.c`, with the per-ply routines that can leave into
       the loop (`175A`, `1778`, `1796`), whose exits are now jumps in
       it: *done*. The whole search is hand-written, with Lang's stack
       layout. Then, from functional equivalence on (the same moves,
       registers and memory but for the stack, at every make; the
       user's decision, 2026-12-13), Lang's stack layout is replaced
       step by step: the undo records of make and unmake are in a C
       array (`engine/makemove.c`), and the search's frames in a C array
       of ply records (`engine/search.c`): *done*. Both are emptied where
       the game loop starts again with an empty stack (`mov sp,947C`: the
       lifter emits `psion_stack_reset()` there). The even steps'
       per-ply routines (`1706`, never used through UCI) have frames of
       their own on the machine stack and now stop with a fault. And the
       return addresses: a hand-written routine returns `HAND_RET` and
       hand-written code calls routines with `psion_call`, so no return
       addresses are pushed between hand-written routines; only calls
       between lifted and hand-written code cross the machine stack
       (`docs/porting/lifter.md`): *done*. The move lists were already plain
       arrays at fixed addresses in the hand-written move generator. `make handdiff` compares functionally: it leaves out
       SP, the stack (`9080`..`947F`), `5A4C` and `06FE`. The driver's paths for the levels and
       modes the UCI program does not use (5A6B clear, level 0's random
       choice, the even steps) are checked only by reading; a per-ply
       routine that leaves non-locally is called through
       `psion_lifted_call_res`, and where it ends is passed up; parts of the
       search are a kind of their own (`search` in `HANDWRITTEN`): not
       checked call by call, and a non-local exit returns
       `HAND_JUMP | target`, where the lifted code goes on. Next: the
       rest of the search
       (`0D92`..`174A`), the per-ply routines and the driver (`0FFD`);
       then the change to an explicit undo stack and C frames, as one
       step.

     The check compares memory, the registers, and how each byte was
     first accessed (read or written), so it also catches a difference
     in which bytes are read before being written, which is what the
     validation compares. The test positions of `tests/handcheck.py`
     reach every line of the hand-written files except the checks for
     faults, one store in `attacked.c`, the en-passant reply and one
     order of `escape.c`, what is used only in the iterations whose
     counter 5A67 has its low two bits clear (the rotation of the root
     list in `rootlist.c`, `11F8`; `163A` in `lines.c`; the open window
     of `0FD8`; their schedule in `195B`), which the UCI program's levels never have (their steps
     are odd), and in `schedule.c` the levels that the UCI
     program does not use (725A negative, or without a time in the
     table at 0417) and some rarer timings; measured with gcov, with
     `_exit` wrapped so that the counts are written.

     The mechanism is described in [lifter.md](lifter.md):
     - `tools/lift.py` has a table of the routines rewritten by hand
       (`HANDWRITTEN`). Each one's lifted version is still generated,
       as `f_xxxx_lifted`, and is used for an entry in the middle of the
       routine.
     - `make handcheck` builds the UCI program with
       `-DPSION_CHECK_HANDWRITTEN`. In it, every call runs both
       versions from the same state and compares the memory they
       touched and every register. `tests/handcheck.py` runs searches
       in positions that reach every part of the rewritten code, by
       depth and by Psion's own time management.
   - **6c, readable C.** *Done* (2026-12-13..14). With functional
     equivalence as the criterion (the same moves, and the same memory
     outside the stack at every make: `make handdiff`, `make validate`),
     the hand-written code drops what only mirrors the 8086: values in
     emulated registers, flags nothing reads, raw data offsets, address
     labels. A routine called only from hand-written code gets C
     parameters and a return value; one also called from lifted code
     keeps its register interface (and its check call by call) until its
     callers are rewritten. Psion's variables get names
     (`engine/psion_vars.h`). Done: the time management (`0EB1`,
     `0F46`, `0FD8` in `engine/schedule.c`), the repetition test of the
     search and the random numbers (`41B5`, `4186`, in `engine/repeat.c`),
     the end of the evaluation (`engine/evalend.c`: king safety, the
     pinned pieces, the pawn structure, the exchanges and the score as
     functions passing values). An entry of `HANDWRITTEN` can name its
     live outputs (the registers its callers read), and the check of each
     call compares those and memory only. The per-ply routines
     (`engine/plies.c`) as decisions in plain C (`struct ply_eval` in,
     `enum ply_decision` out), with register adapters for the search. The
     search loop and the driver (`engine/search.c`, `1267`, `0FFD`): the
     loop branches on the decisions; the root's time test, the moves
     that matter under threat, going down a ply (the frame, the depth
     budget, the new list), the first moves by phase (recapture, killer,
     the moves), backing up and the scores against the bounds, and the
     driver's tests after each iteration as plain C; the root list and
     the values Lang saved on the machine stack as C locals. The loop
     keeps Lang's labels: its control flow is his. Make and unmake
     (`engine/makemove.c`) and the attack tables' updates
     (`engine/attacks.c`, now C functions of the square and the piece's
     kind) as plain C; make and unmake still end with Lang's registers,
     which their callers read. `make quick` also checks each replay's
     end state and the node counts of six searches (`make nodes`): the
     logs at each make missed a change in the registers make leaves. The set-up of the
     evaluation before a search (`3679`, `3F77`, `3FE5`:
     `engine/setup.c`), hand-written and checked at each call on memory
     (the driver reads none of its registers). The harness's build
     counts the lifted functions that run (`$PSION_LIFTED_COVERAGE`):
     in the recorded searches, only the board's set-up from the
     adapter's position (`3407`, `3483`, and `1F16` from there), the
     root list (`0D8C`), the book (`4249`) and the host's routines. The
     tables the set-up builds (`engine/tables.c`, `kings.c`, `pawns.c`)
     as C functions of their parameters, and the set-up without
     registers; checked through the check of `3679` (it compares the
     bytes read as well: the C code reads memory as Lang's does where
     it differs, a word at a time on the board, both kings' squares).
     `361C` keeps Lang's registers for the game loop. Then the killers and
     lines (`lines.c`), the root list (`rootlist.c`), the per-ply
     schedule (`195B`), the new bound (`17BC`), whether a move can be
     played (`1A51`) and answers a check (`1C22`), the attack walk
     (`attacked.c`, a `struct walk`), the replies to a check
     (`escape.c`) and the evaluation (`evaluate.c`, `sliders.c`,
     `evalend.c`: a `struct eval` with the work list Lang kept on the
     stack) as C functions; the entries the search or the game loop
     call with registers keep adapters, checked at each call on what
     their callers read (a mask in `HANDWRITTEN`). The end of a search
     is compared on the registers the game loop reads there (AX, SI,
     SP, ZF, DF): the others are dead. The per-ply routines
     are called as C (`ply_step()` in `engine/search.c`: the decision,
     with the mate exits of `1799` as two more decisions); their
     register adapters are gone.

     Then (2026-12-14) make, unmake and the move generator as C entries
     (`make_move()`, `unmake_move()`, `gen_moves_except()`); what
     Lang's code leaves in the registers is kept aside (`struct left`
     in `makemove.c`) for the adapters of the game loop's lifted
     callers. The search loop, the sub-search and the driver keep their
     values in named C variables (`iteration_search()`: the move's
     entry, the ply, the phase, make's result, the score and the
     bound), and the one dependency on what make and unmake leave is
     explicit: `tried`, BX after them, compared with the killer and the
     recapture as the move tried before (`13AC`, `136C`). Lang's
     registers are left only at the boundary with the lifted code: the
     driver's entry and return (`244A`), the lifted routines it and the
     search call (`3407`, `30B0`, `0D8C`, `4249`; `0632` the keyboard,
     `0AEF` the display), the evaluation's entry (`2974`, kept for its
     check at each call), and the adapters of the routines the lifted
     game loop calls (`engine/helpers.c`, the register versions in
     `repeat.c`, `attacked.c` and the others, `0E84`, `361C`).

     That completes 6c. The data stays in the flat 64 KB segment,
     behind named addresses; moving it into C structures is the next
     phase.
7. **Out of the flat segment.** Moving the data into C structures. It
   needs everything that touches the data to be C first, so it starts
   with what still runs lifted outside the search:
   - **The game loop.** *Done* (2026-12-14): `engine/game.c`, rewritten
     by hand (see [harness.md](harness.md#the-game-loop)). The adapter
     no longer drives the lifted loop through stop points and Psion's
     keyboard poll: it calls the loop's functions for psion-uci's keys.
     The same UCI session gives the same data segment at every search
     start as with the lifted loop, byte for byte.
   - **The engine routines the loop and the search still called
     lifted.** *Done* (2026-12-14): the board's set-up (`3407`, `3483`,
     `33D9`: `engine/board.c`), the book (`4249`: `book.c`), what the
     engine shows (`0416`..`0C26`: `display.c`, the drawing gone, the
     memory it keeps and Psion's messages left), the clock (`0B7B`) and
     the keyboard poll of the search (`0632`, in `game.c`), and the
     root list's entry (`0D8C`). No translated 8086 code runs in the UCI
     program any more (coverage of the integration tests): `lifted.c` is
     there for the check of the hand-written routines and the harness's
     replay, and its dispatch (`psion_call()`) for the routines that
     keep Lang's registers. The segment at each search start is the
     same as before but for the dead stack below SP.
   - Then the data itself, structure by structure. First the analysis:
     [data.md](data.md) (a map of the segment from a trace of every
     access, the addresses stored as data, the shared memory, what the
     adapter reads, a first proposal and an order of work). *Done*
     (2026-12-14): every structure is reached through a typed view, and
     in the UCI program the views point to C objects, laid out as
     Lang's. See [data.md](data.md#order-of-work).
8. **The machine model gone.** The aim of phase 6: an engine in plain
   C, with no 64 KB segment, no lifted code and no machine model in the
   program, and with the data in the form the code needs rather than in
   Lang's byte layout. Started 2026-12-15.

   Until then each step was checked against Lang's code itself: the
   hand-written routines against their lifted versions at every call
   (`make handcheck`), whole recorded searches with a hash of the
   memory per make (`make handdiff`), and the segment at each search
   start (the deterministic check). These checks need the data where
   Lang had them, and Lang's registers at the boundaries, which is what
   keeps the code computing with his addresses (`pos8()`, the move
   entries by address, `struct left`, the register adapters). This
   phase gives them up for checks of what the program does:
   - **`make validate`**: the makes of a UCI session against
     psion-uci, make by make, the `info` lines and psion-uci's
     integration tests. These never looked inside the engine. Its
     former steps with the lifted code, the lifter's replays and the
     harness's self-play, went with it.
   - **`make equiv`** (`tests/equiv.py`): a UCI session of 30 searches
     at depth 5 (about 2 million makes) without timing
     (`$PSION_DETERMINISTIC`: no time waited added to the book's random
     number, no clock), every make and `info` line compared with
     `tests/equiv.expected` in two seconds. With `BASE=<revision>` it
     compares with that revision's program and names the first make
     that differs. It runs in CI on Linux, macOS (ARM) and Windows.
   - **`make nodes`**, and `make integration`.

   The steps:
   1. **The equivalence check.** *Done* (2026-12-15): `make equiv`, as
      above, in `make quick` and in CI.
   2. **Retiring the checks against Lang's code.** *Done*
      (2026-12-15). Gone: `engine/lifted.c` (and with it
      `psion_call()`, its dispatch: the game loop and the search call
      the routines directly), the harness (`adapter/harness.c`,
      `adapter/game.c`), `make handcheck`, `make handdiff`, the
      `PSION_ACCESS` and `PSION_CHECK_HANDWRITTEN` builds, the access
      hook, `make validate`'s replays and self-play (and its harness
      build), the segment dumps (`$PSION_DUMPS`), and the register
      entries that only the lifted code called (`1267`, `163A`, `1A51`,
      `1B4B`, `1B69`, `1FB8`, `206B`, `4186`, `4373`; found with the
      linker's `--gc-sections`). `make lift` became `make data` (the
      extraction and `tools/gendata.py`); the lifter and the code map
      stay in `tools/` as the record of phases 1 and 2. The program runs
      the same code as before: the same makes (`make equiv`,
      `make validate`), the same speed.

      Left for the next steps: the register entries the game loop and
      the search still call (`struct psion_regs`, `struct left`: what
      the game loop reads after them was guaranteed by the per-call
      check, so they become plain C calls with the code around them),
      and `machine/`, which now holds only the registers and the data
      segment with its accessors.
   3. **The position by index.** *Done* (2026-12-15). Make and unmake,
      the set-up and its tables (`setup.c`, `pawns.c`, `kings.c`,
      `tables.c`, `board.c`), the end of the evaluation (`evalend.c`),
      the test whether a move can be played (`ply.c`), the move back
      (`search.c`) and the game loop's board compute with squares and
      slot numbers: the board by `CELL(sq)`, the tables by `ATTACKS`
      and `RAYS`, the slots by `PIECES(side)->at[n]` and the like, the
      pawns' masks by index, the evaluation's tables at their base plus
      the square. `pos8()`, `pos16()`, `CELL_AT()`, `LIST_WORD()`,
      `pawn8()` and their kin are gone; the undo stack keeps squares;
      `5A4C` holds the king's square (`0704`..`0707` held threats and
      a square's byte already). Checked by `make equiv`, whose session
      got four positions for the code it did not reach (the late middle
      game's files, the queen's side shelters, pawns on the seventh
      rank), with their expected results from the program before; with
      them every changed line but a branch of `setup_pawn_file()` and
      the new faults runs in it (gcov). The same speed.

      Left as Lang's, for the next step: what the position stores (a
      slot's square as its board address, the lists' first slots and
      heads as addresses of their words, `7056`), the values Lang's
      registers carry out of make, the attack test and the board copy
      (BX, DX, DI, SI: the search compares BX with the killer), and the
      attack test's walk itself (`attacked.c`), which keeps his
      registers for the game loop's calls. Where a walk in the
      evaluation could run past a list (it does not, in the session),
      the code now faults instead of reading on.
   4. **The other structures by index.** *In part* (2026-12-15):
      - *done:* the search's variables (`6FFE..7161`: the killers, the
        set-up's counts, the ply counter, the list bases and the lines,
        `VARS`) as one C structure in Lang's layout (the list bases of
        the plies beyond 12 are words of the lines, as in his memory),
        the bounds and the per-ply routines as arrays, `bound_at` (Lang's
        BX) as an index (`bound_p2`); the state, the game's and the
        position's variables as C objects; the generator's and the
        evaluation's scratch (`06FC..0709`), the display's state, the
        text line, the book's choice, the root moves' table (by row)
        and the sub-search's sorted list (by place) as C objects.
        `var8()`, `view16()` and `bound16()` are gone; `psion_place()`
        keeps only the regions still reached by address.
      - *kept by Lang's addresses, by decision (2026-12-15), after the
        game loop lost its registers:* the move lists and the history.
        They are C objects of their own; only their numbering is
        Lang's, and it is not regular: the user's list at `7C32` is two
        bytes off the 4-byte rhythm of the search's lists from `9074`,
        so that no one array of entries holds them all; the book's
        path runs through the history and then a region of its own,
        chosen by the address, and reads single bytes of the moves; the
        repetition test's parity is the parity of a history address.
        Converting the numbering would change no behaviour and add
        risk. The same holds for what the position stores (a slot's
        square as its board address: the attack test's walk reads past
        a list's end as Lang's).
      - *kept on purpose:* the evaluation's tables by Lang's addresses
        (`eval8()`): his data (the kinds' rows at `073E`) holds their
        addresses as the tables' names.
      - *the rest, planned (2026-12-16)*, now that the segment is gone
        and the buffers' layout is free (the only constraint: the same
        makes and `info` lines):
        - **A. The history by index**: `GAME->history_end` and
          `STATE->takeback_end` as word indices into the history (the
          start mark at index 1, the first move at 2); a ply's offset
          `PLY2 / 2` words; the repetition test's parity on indices
          (only positions are compared, so the base does not matter);
          the book's walk of its path (the history, then a region of
          its own, chosen by the address, read by bytes) with two
          cursors and words.
          *Done* (2026-12-16): `HIST(i)`, `BOOK_PATH(j)` (the path's j
          with the history's j + 1); the book's origin walk reads words
          back to the start mark. (The path was never mixed with the
          history: each walk stays in one; Lang's code used one byte
          accessor for both.)
        - **B. What the position stores**: a slot's square as the
          square (-46h captured), the lists' first slots and heads
          (`5A44..5A4B`) as slot numbers; make's BX (which the search
          compares with the killer) still Lang's value, computed; the
          attack test's walk by slot number, keeping where it stopped;
          its reads past a list's end after a king is captured kept as
          Lang's (an emulation of his layout there), checked on the
          bot's crash session of 2026-12-13 besides the usual checks.
          *Done* (2026-12-16): a slot keeps its square as Lang's board
          address less `5B00` (`CAPTURED` = `FFBA` for his `5ABA`): the
          low byte and all differences are his, and so is the page test
          by which unmake knows a captured piece; the lists' first slots
          and heads are slot numbers, and the attack test's walk starts
          from Lang's address of the slot's square word (`SLOT_AT()`);
          its reads past a list's end translate the word read as Lang's
          code would take it (`at_word()`). The bot's crash session does
          not reach a king capture in its replays, so that path is
          equal by construction (the subtraction moved from the callers
          into `at_word()`), not by a run.
        - **C. The move lists by entry** (the largest: ~140 places):
          `struct entry` arrays (the search's lists down from Lang's
          `9074`, with `LIST_BASE` as indices; the user's list at
          `7C32` with the hint; the list kept at `7C78` with its mark
          at `7E74`), entry handles as `struct entry *` (the state's
          entries then `&STATE->last`); first a survey of the places
          that rely on buffers being next to each other (the copy of a
          list's top to `7C7C`, the driver's copy back, the sorted
          moves on top of a list). Optional: it is readability only.
          *Done, in a revised form* (2026-12-16). The survey found that
          the search's lists rely on their layout (a ply's list starts
          where its parent's ends, and the search writes just above its
          start, into the parent's list), and that in a deep search they
          run over the kept list and the user's list, which is harmless
          (neither is read before it is written again) but unbounded
          further down (bug 3, docs/bugs.md). So the search's lists keep
          the whole of Lang's buffer at his addresses (the same capacity,
          the same fault); the kept list is an array of its own
          (`psion_kept`, its mark at `KEPT_MARK`); the user's list (with
          the hint and the board kept) a buffer of its own, reached by
          handles 1600h above Lang's addresses (`USER_LIST_TOP`,
          `USER_HINT`, `USER_BOARD`). An entry is reached through its
          handle and the entry accessors (`entry_move()`, `entry_info()`,
          `ENTRY()->flags`), the words copied a word at a time through
          `ml16()`. `LIST_BASE` stays a 16-bit handle (it shares words
          with the lines), and so entries stay handles, not pointers.
        - **D. The evaluation's tables**: kept by Lang's addresses (see
          above).
        Each checked by `make equiv` per sub-step, gcov on the changed
        lines, `make validate` and `make integration` before a commit,
        and the speed.
   5. **Endian-free**: the word/byte unions (`struct cell`,
      `struct att`, `5A4C`) become separate fields, the `#error` for
      big-endian hosts goes, and a big-endian CI job (s390x under
      QEMU) shows it. *Done* (2026-12-16): a word that Lang's code also
      reads as two bytes is kept as its two bytes, low first, with
      accessors for the word: the move entry (`emove()`, `einfo()`,
      also the state's two entries at `5A6E` and `5A80`), the board's
      cells (`cell_word()`), the attack counts (`att_word()`), the ply
      counter (the low byte of `LIST_BASE(0)`: `set_ply2()`), the
      pawn structure's score and last file. `5A4C` is two fields, the
      king's square and the repetition test's parity (each use writes
      it before it reads it). The piece lists are a C object of words,
      and the walk past a list's end reads them by index. The byte
      arrays were already read and written a byte at a time (`ml16()`,
      `hist16()`, `eval16()`), and the image the objects start from is
      0 in every region of words (or `FFFF`). The `#error` is gone;
      the CI job `big-endian` builds with `s390x-linux-gnu-gcc` and runs
      `make equiv` under `qemu-s390x`.
   6. **The rest of the segment**: Psion's interface data (the key
      tables and letters, the texts) as the adapter's data, the game
      loop's simulated stack gone, `psion_mem` gone.

      *The game loop without Lang's registers: done* (2026-12-15,
      before the rest of step 4, at the user's choice):
      - the interface between the engine and the adapter is typed: the
        search's keyboard poll returns the key (`psion_host_poll()`),
        a message is its number (`psion_host_message()`), the moves
        made and recorded are reported with the move
        (`psion_trace_make()`, `psion_trace_move()`); the adapter read
        nothing else of the registers it was given;
      - the search's driver (`0FFD`) is plain C (`search_driver()`:
        whether it found a move, and its entry), and with it the
        set-up (`setup_evaluation()`) and the root list
        (`root_scores()`);
      - the routines the game loop called with Lang's registers are
        plain C (`helpers.c`, `gives_check()`, `repeated_twice()`,
        `time_used()`, `piece_values_plain()`, make, the evaluation,
        the generator): for each call the loop's code was read for the
        registers it uses afterwards; it uses none but SI (which make
        keeps), the board helpers' AL, `28D2`'s DI (the history's new
        end) and the repetition test's ZF;
      - `engine/game.c` keeps Lang's labels but no registers and no
        machine stack: a key comes back as its byte with Lang's zero
        and sign flags (`struct key`: in set-up mode a piece's letter
        comes back with the sign flag set, after the game-over wait
        with it clear), and what his code kept on the stack at the
        promotion prompt is kept in `prompt`;
      - the register versions are gone (`struct psion_regs`,
        `HAND_RET`, the `psion_...(struct psion_regs *)` entries), and
        with them the move generator's word on the machine stack and
        Lang's SP passed through the search; the constant lists at
        `0834..0875` are read from Lang's data (`data8()`), which they
        are.
      Checked by `make equiv` (identical), `make integration` and
      `make validate`. Left in the segment: Psion's interface data
      (the key letters and tables, read by the game loop with
      `psion_rb()`), and the regions still reached by address (the
      move lists, the history, the evaluation's tables, the game's
      board and start position).

      *The segment gone: done* (2026-12-16). The adapter builds the image
      of Psion's data segment (`psion_image`, `adapter/psionmem.c`) and
      gives it to the engine once (`psion_engine_load()`), which copies
      its regions into its objects and the bytes of Psion's interface it
      reads (the set-up and promotion letters, the key tables, the key
      letters: `psion_ui8()`) into arrays of its own. `psion_mem`, its
      accessors (`psion_rb()` ...), the fault net for the regions' old
      places (`psion_moved`) and the map's tracer (`make datamap`,
      `adapter/tracer.c`: it traced the accessors' calls) are gone;
      `machine/` (renamed `support/` afterwards) keeps the parity table
      and the count of the writes of
      0 to the board (the node count). Lang's addresses remain as the
      numbering of the regions the code still reaches by them
      (`psion_place()`), at no cost.

   Each step is checked by `make equiv` (identical makes and lines),
   `make validate` and `make integration`, and the speed is measured
   before and after.
9. **Stateless searches.** A search depends on the searches before it
   in the process ([engine.md](../engine.md#what-a-search-inherits)):
   the killers are never cleared, not even by `ucinewgame`, and the
   random number runs on. This goes against UCI, where a `position`
   and a `go` should say what is searched: the same command can give
   another move after other searches, a game is played with the
   killers of the games before it, and bug 1's crash could not be
   replayed ([bugs.md](../bugs.md)). A killer is kept by ply, not by
   position, so after a GUI jumps to another position the old killers
   are noise in the move order, unlike a hash table's entries. Planned
   2026-12-19; done 2026-12-20 but for the match.

   - **The killers:** set back to the image's values at each
     `position`, so that a search depends only on the position, the
     moves before it and the settings.
   - **The random number:** from the position (or a fixed value at
     `ucinewgame`), so that the book's choices and level 0's are
     repeatable; under `$PSION_DETERMINISTIC` as now.
   - **Psion's behaviour kept as an option:** a UCI option (off by
     default) keeps the state from search to search as Lang's code
     does. `make validate` and `make equiv` compare whole sessions
     with psion-uci, which keeps the state, so they run with it on;
     "plays exactly as psion-uci" then holds with the option on.
   - **The strength:** the old killers may help a little within a
     game (the next search starts near the last, though two plies
     on). A match against v4.3 on the CCRL setup
     ([strength.md](../strength.md)) measures the default; done
     after the change, not before.

   It also simplifies phase 11: without the killers and the random
   number carried over, a search needs no state from the ones before
   it, and only the game (the position, its history, the time used)
   is passed from search to search.

   Done (2026-12-20): the adapter sets both before each search, before
   Psion looks in its book (`start_search_state()` in
   `adapter/uci.cpp`, with `psion_game_clear_killers()` and
   `psion_game_set_random()`; the random number is a hash of the board
   and the side to move). One more thing went on from search to
   search: the node count, half the writes of 0000 since the start,
   so that a search's count could be one more or less after other
   searches; it is now half the search's own writes (with `Keep State`
   as before, as psion-uci counts). The option is `Keep State`;
   `make equiv`, `make validate` and `tests/compare_depth.py` turn it
   on, and all pass. A new integration test (`test_stateless`) checks
   that a search after three others gives the lines of a new process.
   The match against v4.3 (2026-12-21, v4.3-12-gdec0db6, so with
   phase 10's first steps too): 2054 ± 19, and −7 ± 17 Elo game by
   game: no measurable change ([strength.md](../strength.md)).
10. **A position and a search, as in Fruit.** Fruit and Stockfish run
    a UCI loop around a core that is a library: `position` sets a
    position object, `go` calls `search(position, limits)`, which
    returns the best move, and the search reads `stop`, `ponderhit`,
    `isready` and `quit` while it runs (Fruit polls the input in the
    search; Stockfish's main thread reads it while its threads search,
    and sets flags). The UCI loop and the polling here are much like
    Fruit's (`adapter/uci.cpp`, [uci.md](../uci.md)). The core is not:
    between them sits Lang's game loop (`engine/game.c`), which models
    Psion as a program with a keyboard and a user, because the port
    replays psion-uci's keys:
    - the GUI's position is reached **incrementally**, by editing
      Psion's game (`sync_position()`): moves as F3 F3, Enter, Enter
      (and a promotion's letter), takebacks (`T`), a new game (`$`),
      a FEN through set-up mode, two-player mode switched on, with
      retries, and positions Psion refuses (after a game's end) given
      up as unsupported;
    - `go` runs the search when the game loop says it is Psion's turn
      (`PSION_GAME_SEARCH`), and `psion_game_play()` plays the move
      found in Psion's game;
    - a `stop` is the key MOVE-NOW at a keyboard poll, the time
      management is Psion's level schedule on a clock the adapter
      ticks, and the `info` lines come from the writes Psion made for
      its screen (`struct psion_analysis`).

    That was needed to follow psion-uci key by key; with the adapter
    no longer pressing keys it is not. Planned 2026-12-19, done
    2026-12-20. The steps:
    1. **The position set, not synced.** `psion_set_position(start,
       moves)` sets Psion's game from the start position or a FEN and
       the moves, from scratch at every `position`: no takebacks, no
       new games, no two-player mode, no retries, nothing refused. The
       piece slots must come out as now (they order the moves, so the
       searches): from the start position by making the moves, which
       is what Psion's takeback does too (it plays the game again from
       its start); from a FEN in `SetupKeys()`'s order, as the set-up
       mode puts them. Then `make validate` and `make equiv` still
       hold.

       First the adapter (2026-12-20): `set_position()` replaces
       `sync_position()` and sets Psion's game from scratch, before
       each search and for each new position, still with Psion's keys:
       a new game, the set-up of a FEN, two-player mode, the moves.
       The takebacks, the retries and the sync's planning are gone.
       The searches are the same: `make validate` passes, and
       `make equiv` has the same makes in all 30 searches; with
       `Keep State` the random number counts other keys, so one book
       choice changed, and some node counts by one (the writes of
       0000 between the searches), so `tests/equiv.expected` was
       written again. A game of 300 plies is set up in about 4 ms.

       Then the engine (2026-12-20): `psion_game_set_position(setup,
       moves, n)` in `engine/game.c` does it without keys: a new game,
       two-player mode, a FEN put on the game's board as set-up mode
       would (the squares that keep the start position's piece keep
       their castling rights) and ended as F3 does (`267A`), and each
       move looked up in the user's list and played as typed (`2606`),
       without psion-uci's F3 F3 before it. `make validate` passes and
       `make equiv` has the same makes (with `Keep State` the random
       number again sees other passes of the input loop, so
       `tests/equiv.expected` was written again). A game of 300 plies
       now takes about 2 ms. Step 1 is done.

       Step 2 (2026-12-20): `psion_game_think(&move)` does what `C` and
       the game loop do up to the search (`244A`), searches, and
       returns the move without playing it (`244D` is not run); the
       adapter decodes it on the board it searched. MOVE-NOW is
       `psion_game_move_now()`, called from the poll (`psion_host_poll()`
       returns nothing now), as the key did there (`0662`), less the
       clearing of Psion's text line. Since Psion no longer plays its
       move, a `go` without a new `position` needs no takeback, and the
       last `info` line's node count no longer includes the make of
       Psion's move and the scoring of the replies after it (20 to 40
       nodes); `tests/nodes.expected` and `tests/equiv.expected` were
       written again. The makes are the same, and `make validate`
       passes. The info lines and the polls already were callbacks
       (`struct psion_analysis`, `psion_host_poll()`).

       Step 3 needed no change: with Psion's own time management the
       adapter already replaces the normal and the most time that
       Psion computes from its level's schedule (`Nodes_SetSearchTimes()`,
       from `go`'s limits), and without a clock the level is Infinite;
       and since the game is set from scratch, the time used
       (`GAME->time_used`) is the schedule's for the game's ply
       (`time_used()`, `0E84`), not what earlier searches spent.

       Step 4 (2026-12-20): the UCI path no longer types keys. Level
       Infinite and easy mode are set (`psion_game_set_level()`,
       `psion_game_set_easy()`) instead of typed with `L` and `E`, and a
       failed set-up is left with `psion_game_set_position()` instead
       of `$`. What is left of the game loop there is inside the two
       calls, which take the paths of Lang's code for a new game, the
       set-up, a move typed and `C`; the keys (`psion_game_new()`,
       `psion_game_enter()` and the like) serve the interactive mode,
       which plays a game as psion-uci does, and the start (`2`, as
       psion-uci types ahead). With `Keep State` the random number
       again sees fewer passes of the input loop: two book choices in
       `tests/equiv.expected` changed. Phase 10 is done.

       5. **The position set directly** (added and done 2026-12-21).
       `psion_game_set_position()` no longer goes through the game
       loop: a new game (the reset of `$`, `new_board()`), a FEN put on
       the game's board and set up by set-up's end (`setup_done()`,
       267A), then each move found among the legal ones, made and
       recorded as at 2606, with the draw test of 241D after it (a draw
       ends the game, as before). Nothing is typed and no key's path is
       taken. The loop's way stays as `psion_game_replay_position()`
       for `Keep State`: after each move the loop scores the user's
       moves and asks the book for a hint (24AD) and counts the random
       number up (2597), which psion-uci's sessions depend on. Checked
       with `Keep State` off against the previous build, make by make
       (`tests/equiv.py --stateless --base`): the session, and 300
       positions from the games of the v4.3 match and 300 FENs from
       them with moves after, all the same. A 447-ply game is set up
       and searched to depth 1 in 1.5 ms instead of 6.6. The adapter
       now resets the game's status itself for a position set
       directly, which shows none.
    2. **The search as a function.** `psion_search(limits, callbacks)`
       returns the move and does not play it. MOVE-NOW becomes a stop
       flag; the `info` lines and the polls are callbacks.
    3. **The time.** Psion's time management stays, fed by `go`'s
       limits; the time used that the level's schedule keeps from move
       to move (`GAME->time_used`) comes from them too, so it is no
       longer game state.
    4. **The game loop** is then off the UCI path. It stays, as long as
       it is needed, for the comparison with psion-uci.

    With phase 9, a search is then a function of the position, its
    moves, the limits and the settings. That is also most of what
    phase 11 asks, which is left with the narrowing of the arguments.
11. **No globals.** The engine's data is still global: the objects of
    `engine/views.c` (Psion's variables, about 30 KB), the table of
    `psion_place()` (`psion_region_of`, 64 KB), and the statics of
    `makemove.c` (the undo stack), `search.c` (the frames), `game.c`
    (the game loop's state) and `analysis.c`. The aim: each function
    gets the data it uses as arguments, and nothing else. Planned
    2026-12-18, started 2026-12-20, done 2026-12-21: the engine has no
    writable globals; it comes in three parts (the engine, the search,
    the position), and each function takes the smallest that has what
    it uses, checked by the compiler. The globals are listed in
    [engine.md](../engine.md#the-globals). Phases 9 and 10 come first:
    after them no state passes from search to search (the killers and
    the random number reset, the position set from scratch), and the
    game loop is off the UCI path.

    The size of it (v4.3): `STATE` is used about 200 times in 19 files,
    `GAME` 100 times in 12, `ENTRY` 51, `BOUND` 27, `PIECES` 17; the
    other objects 4 to 15 times in one to three files. About 300
    functions.

    The steps:
    1. **No addresses.** The code that still reaches data by Lang's
       addresses (the move lists, the history, the evaluation's tables,
       the board: `psion_place()`, `ENTRY()`, `BOUND`) reaches it by
       index and square instead. As long as an address picks the object,
       the objects have to be at fixed places. `psion_region_of` and
       `psion_region_delta` go.

       Done in part (2026-12-20): the table is gone. About 100 places
       reached it, with an address not known when compiling; nearly all
       are move entries, which live in three places only (the search's
       lists, the user's list, the state's two entries), and `ENTRY()`
       now picks among them by comparing (`entry_place()`); the few
       others compare with each region in turn (`psion_place()`). The
       speed is the same (1.8 to 1.9M nodes per second either way in a
       benchmark of four searches to depth 9), and so are the makes. The
       addresses themselves stay: an address minus its region's base is
       an offset into the region's object, which works as well when the
       objects are in a structure behind a pointer (step 2). Turning
       them into indices is left to step 3, where it makes a routine
       clearer.
    2. Done (2026-12-20), in its first form: `struct psion_engine` (end
       of `engine/psion_vars.h`) holds all the objects of `views.c`
       and the statics of `makemove.c`, `search.c`, `game.c`,
       `analysis.c` and `views.c`; its one instance is reached through
       `psion_e`, a constant pointer for now (so that the compiler need
       not load it again after each store through a byte pointer). The
       old names are macros over it, through accessors defined after
       the structure (the header's helpers use the objects before their
       types are complete). The loader copies the image's regions by
       their offsets in the structure. The engine's writable data is
       now that one object (26.6 KB) and the pointer; the makes are the
       same, `make validate` passes, and the speed is the same. Passing
       the pointer from the entry points is the start of step 3.
    3. Begun (2026-12-20) in two halves, the mechanical one first: every
       engine function that uses the engine's data, directly or through
       a callee (316 of 351, found from the preprocessed code and the
       calls), takes `struct psion_engine *eng` as its first argument,
       and the public calls too; the adapter makes the engine
       (`psion_engine_new()`, `psion_io_engine`). The macros of step 2
       now go through `eng`, and the count of zero writes
       (`psion_board_zeros`, in `support/` until then) is in the
       structure too: the engine and `support/` have no writable
       global left. The makes and the speed are the same, and
       `make validate` passes. The second half, giving each function
       only the parts it uses, is next.

       What stood in its way were Lang's addresses: an address not known
       when compiling could reach any region, so every function seemed
       to need everything. The last such place (`at_word()`, a walk past
       a piece list's end) now reaches its two regions only; the move
       entries' (`ENTRY()`) are the search's lists, the user's list and
       the state. Which members each function then uses, through its
       callees too, was read from the object code with the accessors
       not inlined. The first part (2026-12-20): `struct
       psion_position`, inside the engine, holds the board, the piece
       lists, the position's variables, the evaluation's tables and
       scratch and the count of zero writes. The 48 functions that use
       nothing else (the attack tables, the attack tests, the sliders'
       scans, the walks of the board and its helpers in
       `psion_vars.h`) take `struct psion_position *` instead of the
       engine; their callers pass `PSION_POS(eng)`, and the macros of
       those members take either (`_Generic`), so that the compiler
       holds a narrowed function to the position. The makes are the
       same, `make validate` passes, and the speed is the same or a
       little better (1.90 against 1.88M nodes per second).
       The engine is now built with
       `-Werror=incompatible-pointer-types`, so that a narrowed function
       cannot pass its position where the engine is wanted (the position
       is the engine's first member, so such a call would still work, by
       accident). That caught two slips of the first part (movegen.c's
       own `pawn()`, named like attacks.c's), and drove the second:
       narrowing a callee where a narrowed function called it, and
       widening back the ones that turned out to need more (the
       unmake's undo stack). 82 functions take the position now, among
       them the evaluation tables' helpers (`eval8()` and the others,
       which take either through `PSION_POS`), the pawn and king
       tables' set-up and the square tables.

       The search next (2026-12-20): `struct psion_searcher` holds the
       position and what the search uses besides it (the state, the
       search's and the game's variables, the history, the move lists,
       the bounds, the undo stack, the frames, the analysis's
       handlers); the engine holds it and the rest (the display and
       text, the book, the game's board and start position, the
       interface's bytes, the game loop's own). `psion_place()` takes
       any of the three parts, and reaches only that part's regions: a
       constant address beyond them is an error when compiling. All
       internal functions were narrowed tentatively, the compiler
       widening back those that needed more: 85 take the position, 128
       the search, and the engine is left to the game loop, the
       display, the book, set-up, the search's driver
       (`iteration_search()`, `search_driver()`) and the public calls.
       The makes are the same, `make validate` passes, and the speed is
       the same (1.90 against 1.87M nodes per second).

       Lang's mixed structures next: the fields of `STATE` and `GAME`
       that are the position's (the side to move, the plies since the
       last irreversible move, the kings' values) went to the position
       (`PSTATE`), the game loop's (its mode, where a takeback stops,
       the user's side, two-player mode, the analysis display, what is
       shown) to the engine (`LOOPV`), each loaded from its address;
       their places stay as `unused_` fields, so that the move entries
       in the state keep their addresses. No more functions take only
       the position (those that use the side to move use the search's
       lists or variables too), but the search holds none of the game
       loop's data now: eight functions that read it (`compute()`,
       `two_player()`, `show_line()` and others) take the engine. Same
       makes and speed; `make validate` passes.

       Step 4 (2026-12-21): the constant data. Lang's tables
       (`psion_engine_data`, through `data8()`) were constant already.
       The start-up image is now built once by the adapter and given
       once (`psion_engine_load()`): the engine copies its structures'
       start values from it and keeps a pointer to it, reading the
       interface's bytes (`psion_ui8()`) there instead of from copies
       of its own. The image's two sources stay as they are (Lang's
       engine data and Psion's interface data are under different
       terms). Same makes; `make validate` passes.

       Last, the macros of step 2 (2026-12-21): the 82 that read `eng`
       without naming it (`STATE`, `CELL(sq)`, `POSV`, the files' own
       for the undo stack, the frames, the game loop's variables) take
       it as their first argument (`STATE(eng)`, `CELL(eng, sq)`), so
       that what a function uses is in its text; the files' aliases of
       single members are member accesses now (`eng->nundo`). The
       rewrite left the preprocessed source of every file the same
       (before the aliases went); the makes and the speed are the same,
       `make validate` passes.
       Then each function's part is named by its type (`pos`, `sr`,
       `eng`), so that `CELL(pos, sq)` says which part it reads.
    2. **One structure.** The objects and the statics are gathered in a
       `struct psion_engine`, passed by pointer from the engine's entry
       points. The old names stay for now, as macros over that pointer:
       a mechanical step, with the same makes.
    3. **The arguments.** Routine by routine, each function gets only
       the parts it uses (the board and the piece lists for the
       generator and make, the evaluation's tables for the evaluation,
       the game's variables and the clock for the time management), and
       the macros of step 2 go. This is where the design is.
    4. **The constant data.** The start-up image and the interface's
       bytes (`psion_ui8()`) become constant data passed in once.

    Each step is checked by `make equiv`, `make validate` and `make
    integration`. The risk is speed: the globals are at fixed
    addresses, and a pointer passed through make, the generator and the
    evaluation can cost some percent unless it stays in a register. So
    the speed is measured after each step, not only at the end.

12. **A readable game loop.** Done 2026-12-21.
    `game.c`'s loop (`loop()`, about 210 lines) is Lang's code between
    searches as a state machine: one function entered at one of 14
    labels (`enum label`: `E_23FA`, `E_2606`, ...), with gotos between
    22 labels named by his addresses (`L240B`, `L24AD`, ...), and
    returning where his code waits: for a key (`PSION_GAME_INPUT`,
    `_SETUP`, `_OVER`, `_PROMOTION`) or before the search
    (`PSION_GAME_SEARCH`). Around it, about 180 lines turn keys into
    what his loop did with them (`input()`, `enter()`, the key tables
    at 0682.. read from the image, `dispatch()`, `handler()`, `struct
    key` with his zero and sign flags). The state machine was needed
    while the adapter drove the engine by keys, as psion-uci drives
    Psion. Since phase 10 the UCI path no longer does: a position is
    set directly and `psion_game_think()` only passes through the loop
    to Psion's turn. The keys are left to the interactive mode (F3 F3,
    Enter, Enter, the promotion prompt, `C`, `2`) and the loop to the
    interactive mode and the `Keep State` replay (which goes through it
    so that the user's moves are scored after each move, as psion-uci's
    are).

    1. **Names.** The labels and the entry points get names that say
       what happens there, with Lang's address in a comment: `L23B5`
       `start`, `L23D1` `new_game`, `L23FA` `position_set`, `L2405`
       `board_copied`, `L240B` `move_played`, `L240E` `turn_begins`,
       `L241D` `next_turn`, `L244D` `psion_moved`, `L247A`
       `psion_has_no_move`, `L248E` `user_has_no_move`, `L2490`
       `mate_or_stalemate`, `L2498` `game_over`, `L24A6`
       `other_side`, `L24AD` `users_turn`, `L254F` `hint_chosen`,
       `L26E0` `illegal_position`, `L2591`/`L2594` `status_shown`,
       `L2597` `wait_for_key`, `L25ED` `wait_in_setup`, `L2606`
       `user_moved`, `L25D4` `after_command`; `enum label` the same
       (`E_USER_MOVED` ...); `struct key`'s flags as what they mean
       (no key, a move or a piece, a command). A comment at the top of
       `loop()` draws its flow (the turn: Psion's → search → its move;
       the user's → the legal moves, the hint → a key → the move). No
       code changes: the compiled code must be the same, byte for
       byte, which checks it.
       Done (2026-12-21): `game.o`'s code is the same. (`L2594`, a
       key that does nothing, is `key_unknown`.)
    2. **Functions instead of labels.** The loop cut at its labels into
       functions, each a stretch of Lang's code that ends in a return
       or in a call of the next: `move_played()` (240B..241D: the line
       cleared, the repetition test, whose turn), `psion_moved()`
       (244D), `game_over()` (2498), `users_turn()` (24AD..254F: the
       user's list, the scores, the hint or the book's move),
       `wait_for_key()` (2591..25ED), `user_moved()` (2606). Its back
       edges (a move played, then the next turn) become calls, and
       none loops: each call chain ends at a wait or at the search, a
       few calls deep. The interface stays (the states, the keys), so
       this is checked as before: `make validate` and the comparison
       make by make with the previous build.
       Done (2026-12-21): both checks give the same makes; `enum label`
       is gone, and the key handlers call the function they go on at.
    3. **No state machine: the adapter holds the loop.** The engine
       offers operations, each straight code, and the adapter decides
       what comes next, as a UCI engine's own loop does:
       - `psion_game_new()` and `psion_game_set_position()` (as now);
       - `psion_game_think(&move)`: at Psion's turn, the search, the
         move not played (as now, without going through the loop);
       - `psion_game_play(move)`: a move played, Psion's (244D: with
         the list kept for its next search) or the user's (2606: with
         the default time per move and the evaluation), then
         `move_played()`: whether the game is over (a draw, or no legal
         move: mate or stalemate) and whose turn it is;
       - `psion_game_end()` (as now), the level and easy mode (as now).

       What waits is the adapter: its interactive mode becomes a loop
       of its own (read a move, play it, think, play Psion's, print
       it), over the same calls as UCI. Gone are the keys and all that
       serves them: `input()`, `enter()`, the promotion prompt (a
       move comes with its piece), set-up mode by keys (a FEN comes
       through `psion_game_set_position()`), `dispatch()`, the key
       handlers but the ones the operations keep (the takeback,
       `278D`, if the interactive mode is to have it), the states
       `PSION_GAME_INPUT` .. `_PROMOTION`, the cursor, and the
       interface's bytes in the image (`psion_ui8()`, the key letters
       and tables: what is left of phase 11's step 4). Psion's
       messages (`psion_host_message()`) go too: the adapter learns
       an illegal move or the game's end from the calls' results.

       `Keep State` stays: its replay plays each move with the user's
       turn before it (`users_turn()`: the scores that leave the
       killers and the random number as psion-uci's do), and counts
       the random number up as often as the input loop does now.
       `make validate` (which compares with psion-uci make by make)
       and `tests/equiv.expected` must not change; if the random
       number's count cannot be kept, the book choices that change are
       checked and explained, as in phase 10.
    4. **The docs.** `docs/engine.md`'s game loop and `docs/uci.md`'s
       interactive mode, as the code then is.

    Done (2026-12-21), all four steps. How step 3 differs from the plan
    above:
    - The user's move and Psion's are two calls, `psion_game_play()` and
      `psion_game_play_found()`; `psion_game_drawn()` replaces
      `psion_game_end()`, since the adapter sees mates itself.
    - The replay for `Keep State` is `psion_game_set_position()` with a
      flag: the same code, with the user's turn after each step. The
      random number's count is kept, so no book choice changes.
    - Dead without the keys, and gone too: the list kept for the next
      search (`psion_kept`: cleared before every search that could read
      it), the hint, the takeback, the halving of the time used in
      two-player mode.
    - With the key letters gone, the engine needs none of Psion's
      interface data: `adapter/psion_data.c`, `psionmem.c` and
      `psion_engine_load()` are gone, and `psion_engine_new()` sets the
      few bytes that are not 0.

    `game.c` went from 1,235 lines to about 390. `make validate`, `make
    equiv` and, with `Keep State` off, 300 game positions and 300 FENs
    give the same makes as before; setting a position and searching take
    the same time. The interactive mode, which could stop after a few
    moves (pondering is not supported, and easy mode was set only for
    UCI), now plays whole games.

    Steps 1 and 2 change nothing outside `game.c`. Step 3 is the
    architectural change: the engine's interface loses the keys and
    the states, and the adapter's interactive mode is rewritten. Each
    step is checked as phase 10's were (`make validate`, the
    comparison make by make with `Keep State` off, the interactive
    mode by hand), and the speed of setting a position and of a search
    is measured after step 3.

13. **The search without gotos.** *Done (2026-12-21).* `engine/search.c`
    kept Lang's control flow: 84 `goto`s between labels named by his
    addresses, and an array of frames for the plies above. Now the
    iteration's search (`1267`) is a recursion, `search_ply()` and
    `search_deeper()`, with functions for the first moves, the generated
    moves and the scores (see [engine.md](../engine.md)), and the driver
    (`0FFD`) is cut into `choose_move()`, `iterate()` and
    `random_move()`. The frames are the C stack's.

    Lang's code goes on with a ply's "phase" (bits 1..0 of its last
    move's flags) at the end of every list; only the entries of the
    first moves have those bits, so the generated lists end the ply.

    Checked make by make against the build before: `make equiv`, also
    with `Keep State` off, and 1,800 random positions at depths 4 to 6
    (61 million makes), all the same; then `make validate` and searches
    stopped at random times. The speed is the same. Levels 0 (a random
    move), 1, 2 and 11 were compared too, in builds that force them.
    The even steps, which the engine does not support, are checked by
    reading only.

14. **The other files without gotos.** *Done (2026-12-21).* The last 33,
    in `evalend.c` (the exchange, the score), `makemove.c` (make: now
    `capture()`, `move_piece()`, `promote()`, `king_attacked()`,
    `line_opened()`, `record_move()`), `sliders.c`, `book.c`, `pawns.c`
    and `repeat.c`. The engine has no `goto` and no label left, and
    `-Wno-unused-label` is gone from the Makefile.

    Checked as phase 13: `make equiv`, also with `Keep State` off, and
    1,120 random positions at depths 4 to 6 (72 million makes; among
    them castling, promotions and few-piece endings) are the same make
    by make, and `make validate` passes. The speed is the same.

15. **The addresses out of the code.** The addresses of Lang's routines
    and variables, and the registers of his code, which the comments
    kept from the translation, are collected in
    [addresses.md](addresses.md) (`make check` checks that its functions
    exist) and gone from the comments, which say what the code does. The
    object code did not change. *Done (2026-12-21).*

    The numbers left in the code have names (`engine/names.h`: the
    constant tables, the evaluation's tables, the piece handlers, the
    per-ply routines), and squares are written `SQ('f', 3)`. The choice
    of an object by its address (`psion_place()`), its checks and the
    `unused_` fields that kept Lang's layout are gone, and
    `psion_fault()` gives a text only.

    Checked: `make equiv`, also with `Keep State` off, and 1,680 random
    searches at depths 4 to 6 (70 million makes), the same make by make;
    `make integration`, `make validate`, 811 searches stopped at random
    times, and a build with the address and undefined-behaviour
    sanitizers. The speed is about the same.

16. **The reports.** *Done (2026-12-21).* What the engine tells the
    adapter during a search was the writes of the variables psion-uci
    watched; now it is events (`engine/report.c`, until then
    `analysis.c`): an iteration or a root move begun, a new best line
    (from the search's own line, Psion's display copy gone), a fail low or
    high. The adapter gives its times before the search
    (`psion_game_give_times()`) instead of replacing Psion's writes. The
    lower bound of a fail high named the move searched deeper last, not
    the one that failed high, when that one was not searched deeper (a
    repetition): fixed.

    Checked: `make equiv`, also with `Keep State` off, the same; and 600
    sessions of 12 searches each (timed games with Psion's own time
    management, pondering with `ponderhit` and `stop`, `movetime`,
    `nodes`, `depth`, `go infinite`) on a clock counted in makes, so that
    each run is the same: the UCI output of the old and the new program
    is the same but for the fail highs fixed.

17. **Long principal variations.** *Done (2026-12-21).* Lang's lines stop
    at 8 moves (ply 8). Beside them, the engine keeps long lines with the
    same writes to the deepest ply (`LONG_LINE()`, up to 20 moves), and
    reports them unless the adapter asks for his (`Keep State`, as
    psion-uci). His lines, which feed the search, are unchanged.

    Checked: the makes of `make equiv` (both ways) and of 560 random
    positions at depth 5 the same; with `Keep State`, 300 sessions on the
    clock counted in makes give the same UCI output; without it, the same
    output with the lines cut to 8 moves, in a build that checks at each
    line that the long line begins with Lang's (`-DPSION_CHECK_LINES`). In 100 of those
    sessions, 408 of 4735 lines were longer than 8 moves (11 at most), none
    cut or rejected by the adapter's check.

18. **The FEN's halfmove clock.** *Done (2026-12-21).* Set-up mode starts
    Psion's count of the 50 moves at 0; the engine now starts it from the
    FEN's halfmove clock (`struct psion_setup`), the game drawn at 100,
    and the adapter's own count (`GameEnd()`) too, unless `Keep State`.
    Only the end of the game depends on the count, not the search.

    Checked: unit tests of the clock; `make equiv` (both ways) and 560
    random positions at depth 4 the same as phase 17; 300 sessions on the
    clock counted in makes (their FENs with python-chess's clocks, none
    reaching the draw) give the same UCI output.

19. **The bugs of docs/bugs.md.** *Done (2026-12-21).* With `Keep State`
    as the strict mode (Psion 2.13 as it was, `psion_game_set_strict()`),
    the fixes are on by default: bug 1 (draws by the rules, decided by the
    adapter; the engine's count of the FEN's halfmove clock of phase 18
    is gone again, as the adapter counts it), bug 2 (a king next to the
    other king, with a test that sets the case up by hand,
    `tests/unit/test_engine.c`), bug 3 (a larger buffer for the search's
    lists, always). Checked: the makes of `make equiv` and of random
    searches the same, `make validate`, the clock counted in makes.

20. **`--strict` for `Keep State`.** *Done (2026-12-22).* The strict
    mode is a command line option instead of a UCI option: it holds for
    the whole process, and GUIs no longer offer it. The tests start a
    strict engine where they set the option (`test_fifty_move_rule_during_entry`
    relied on the option left on by the test before it); `tests/equiv.py
    --base` asks a build's `--help` which of the two it has. Checked:
    `make equiv` (both ways, and against the build before), `make
    integration`, `make validate`.

The README's limitations, those reasonable to fix (planned 2026-12-22).
All in the default mode only: with `--strict` the engine stays psion-uci,
so `make validate` and `make equiv` hold at each step.

21. **A ponder move after a book move or a fail high.** *Done
    (2026-12-22).* After a book move, the book's reply
    (`psion_game_book_reply()`: the move played, and the book asked as at
    the user's turn); otherwise the second move of the last line of the
    search that began with the move played. In the positions of `make
    equiv` (with a clock, and `go nodes`), every `bestmove` has a move to
    ponder on but the mates in one and the games over. Checked: `make
    equiv` (strict) the same; without `--strict` against phase 20 the
    same makes, the book moves with a ponder move.
22. **Draws by insufficient material** (`GameEnd()`): K v K, K and a
    minor piece v K, K+B v K+B with the bishops on one colour. Psion's
    evaluation is left as it is. *Done (2026-12-22).* Checked: unit tests
    (`test_insufficient_material`), a UCI test, `make equiv` (strict) the
    same; without `--strict` against phase 21 the same but for the
    session's position with a lone bishop, now a draw.
23. **`go searchmoves`:** the root list limited to the moves given, no
    book. *Done (2026-12-22).* The adapter keeps the legal ones (an
    illegal one is reported); the engine leaves the others out of the
    root list before the root's sub-search (`keep_given_moves()` in
    `search.c`, `psion_game_search_moves()`). Checked: a UCI test (with
    underpromotions), `make equiv` (strict), without `--strict` the same
    makes as phase 22.
24. **The node count:** the makes, counted exactly, instead of half the
    writes of 0 to the search board. *Done (2026-12-22).* The moves made
    and not refused (`sr->made`, `psion_game_nodes()`): about 3% fewer
    than the writes' count (2,229,142 against 2,293,376 at depth 8 in a
    middle game). Checked: `make equiv` (strict) the same; without
    `--strict` against phase 23 the same makes and the same output but
    for the node counts.
25. **The book after a FEN:** a FEN position that is in the book is set up
    as the start position and the book's moves to it. *Done (2026-12-22).*
    `psion_book_walk()` walks the book's tree (3,698 entries, 23 plies
    deep); the adapter compares the board, the side to move and the
    castling rights (not the en passant square, which GUIs give or not)
    with each entry that has moves after it (`book_start()`; about a
    millisecond for a FEN not in the book). Checked: a UCI test (with
    and without the en passant square), `make equiv` (strict) the same;
    without `--strict` against phase 24 the same but for the session's
    two FENs after 1. e4, now book moves.
26. **Canonical piece lists:** before each search the piece lists are
    rebuilt from the board in set-up mode's order, so that a search
    depends only on the position (and the game's moves only for the
    repetitions, the fifty moves and the book), and a FEN searches as the
    same position reached by moves. Every search changes: a match
    against v4.4 checks the strength.

    *Done otherwise (2026-12-22).* The piece lists were canonical
    already: `setup_board()` builds them from the game's board before
    every search. The difference was the game's ply: set-up mode puts it
    at 20 or 21 (move 11), and the evaluation's opening term
    (`setup_opening_tables()`, `early = 15h - ply`) counts from it, so a
    FEN in the first ten moves lost the term. Not strict, the term now
    counts from the FEN's move number (`psion_setup.plies`,
    `sr->ply_offset`; move 1 taken as not known, as test suites give
    it). A FEN then searches as the same position reached by moves but
    for the game's history: with it cleared (an experiment), the two
    gave the same searches, node for node; the last move and the
    reversible-move count made no difference. Game searches do not
    change, so no match is needed. Checked: unit tests of the plies, a
    UCI test (a FEN and the moves to it, the same `info` lines), `make
    equiv` (strict) the same; without `--strict` against phase 25 the
    same but for the session's two FENs at moves 7 and 10.

27. **Milliseconds instead of Psion's seconds.** *Done (2026-12-22).*
    Psion counted its search's time in its seconds, in 16 bits, and the
    adapter ran that clock faster than the wall clock (the clock factor,
    300, lowered for long searches). Now the engine's times are in ms
    (32 bits): the adapter gives the target, the limit and the cap in
    ms, and at each poll the ms elapsed (`psion_game_clock()`); "time
    up" when the time passes the most time in that call. The levels'
    schedule stays in Psion's seconds, converted at 300 times as fast
    (`level_ms()`, `level_seconds()`), so the interactive mode plays as
    before. The clock factor, its caps and `--clock-factor` are gone.
    Checked: `make equiv` (both ways) and `make validate` the same (no
    clock); with a clock, the 22 first positions of the session at
    1+0.01, 3+0.03, 60+0.6 and 300/40: the same mean and most time per
    move and depth, within the noise of runs, and the same moves.

28. **No `support/`.** *Done (2026-12-22).* What was left of the
    machine model, the parity table and the count of the writes of 0 to
    the search board (Psion's node count, kept for `--strict`), moved
    into `engine/vars_position.h`: the table `static const`, built by
    the compiler as before (computing the parity instead was 7% slower),
    and the count in `set_cell()`, `set_piece()` and `set_slot()`, its
    only users. The engine's library no longer needs `support.o`.
    Checked: `make check`, `make equiv` (both ways, the same),
    `make integration`, `make validate`; the speed the same.

29. **`engine/` renamed `psion_engine/`** *(2026-12-22)*, to make
    clearer what it is, like its header `psion_engine.h` and its library
    `libpsionengine.a` (`psion/` would clash with the program, built as
    `./psion`). The references are updated, except in this plan's
    earlier phases and the notes of past releases, which describe the
    layout of their time.

30. **The book's choice random again** *(2026-12-22)*. From phase 9 on
    the random number was a hash of the position, so the book chose the
    same move each time in a position, which is not what a book is for.
    Now it is a fresh number before each search (splitmix64, seeded from
    the clock and the process, mixed with the position's hash); the hash
    alone under `$PSION_DETERMINISTIC`. The random number decides only
    the book's choice (and level 0, not used by the adapter), so the
    searches still stand on their own. Checked: `make equiv` both ways
    the same, `make integration` (three runs), `make validate`; from the
    start position six runs gave four different book moves.
31. **Porting leftovers, first part** *(2026-12-23, after a review of
    v4.6)*. Removed: state written and never read (`o_start_position`,
    `start_side`, `level_time`, `step_go_on`, the generator's `dh`,
    `counts.changed`; the repetition test's parity is a local);
    `square_index()`, `eval_at()`, `DATA_SLIDER_STEPS`,
    `psion_engine_data_size`, the `PSION_CHECK_LINES` check and the
    unused returns of the value tables; the call emulated on the move
    list (Lang's return addresses pushed and popped); the register
    `king()` returned, always 0 (the list ends with two words of 0).
    Written plainly: `ply < 0x11`, `s - 4` (the wrap reached only a8's
    border), `a > b` for `above()`, and the routine that only goes
    deeper. The engine's data is no longer in its interface. Checked:
    `make equiv` and the stateless comparison with v4.6 the same.
32. **The rest of the review's first group** *(2026-12-23)*. Comments
    and docs from earlier stages brought up to date (the emulator,
    psion-uci's keys and ticks, the phases, the moving king as a
    defender, the open question of bug 2, `handdiff`, the addresses
    still in the code); `views.c` is `engine.c`, `game.h` is `book.h`;
    the interface header's order and the piece codes; the two set-up
    failures share their code; `make nodes` (strict counts against the
    default mode since phase 24) is gone, and `make quick` is the build
    and `make equiv`. Checked: `make check`, `make equiv`, the stateless
    comparison with v4.6, `make integration`, `make validate`, the
    Windows build.
33. **Tests from the review** *(2026-12-23)*. `make equiv` checks the
    default mode too, against `tests/equiv-default.expected`, and CI
    runs both modes on every platform; the big-endian job also runs the
    unit tests and the integration tests (under QEMU). New tests: the
    interactive mode (replies, and a move that is not legal ignored);
    a captured king (`tests/unit/test_engine.c`: strict, the king next
    to the other taken as a killer would take it, the evaluation and the
    generator's end); Psion's time rules with a clock driven by the
    makes (no new iteration past half the target, the limit within an
    iteration). Checked: `make check` (also under Wine), `make equiv`,
    `make integration`, `make validate`.
34. **The pieces of promotions in the lines** *(2026-12-23)*. psion-uci
    guessed them (the first of q, n, r, b with which the rest of the
    line works); the engine's moves give them (the bits 11h of the
    from-square, as for the move played). By default the lines and the
    move to ponder on now show them; `--strict` guesses as before. In
    the default session one line changes: a knight promotion
    (`g2g1n`), shown as a queen until now. Checked: `make check` (new
    unit tests), `make equiv` (strict the same; the default mode's
    expected file rewritten for that line), `make integration`, `make
    validate`; for a knight fork the line's first move matches
    `bestmove`.
35. **The interactive mode, strict only with `--strict`** *(2026-12-23)*.
    A new engine is strict, and the adapter set the mode only for a UCI
    position, so the interactive mode was always strict (bug 2 not
    fixed, Psion's own draws) while its searches were set up as in the
    default mode. Now the mode is set at start-up; by default the
    interactive game ends by the rules (`GameEnd()`), also after the
    user's move. Moves typed while Psion thinks were dropped (and `uci`
    then changed the mode in the middle of the search): they are kept
    for after its move; `quit` still quits at once. Test:
    `test_interactive_mode`, in both modes (v4.6 fails it). Checked:
    `make check`, `make equiv`, `make integration`, `make validate`.
36. **psion-uci's leftovers in the adapter** *(2026-12-23)*. Removed from
    `chess.cpp` what only a program driving Psion's keyboard and screen
    needed, with its tests: `DeriveMove()` (a move from two boards),
    `SetupKeys()`, `PlanSync()` and `CommonMoves()` (takebacks),
    `EloCycles()` (DOSBox's speed), and the time rules of `--alt-tm`
    (`FailLowMaxTime()`, `WindowMaxTime()`, `ExtensionPercent()`, and
    the eight `TimeParams` fields only they read). In `uci.cpp`:
    `level_set_check()` and `easy_check()` (easy mode is set once at
    start-up; each search sets its level), `game_state.thinking`, the
    unused arguments of the poll. `psion_io.c` is folded into `host.c`
    (`host_engine`, `host_start()`), the poll count is gone, and the
    names from reading DOSBox's memory (`MemoryPv`, `MemoryAnalysis()`)
    are `ReportedLine` and `LineAnalysis()`; `Nodes_Count()` was
    unused. Kept: `BOOK_MOVE_NODES`, as `--strict` must report the
    nodes of a move without a line as psion-uci does. Checked: `make
    check` (629 checks: the others tested only what went), `make
    equiv`, `make integration`, `make validate`, the Windows build.
37. **The engine's hooks named for what they do; strict set once**
    *(2026-12-23)*. `psion_trace_make()` and `psion_trace_move()` were
    built in with `-DPSION_TRACE`, always: they are how the adapter
    stops a search that does not poll and learns the game's moves. They
    are `psion_host_make()` and `psion_host_move()` now, without the
    flag. Strict was kept three times (the adapter's flag, the engine's,
    and an argument of `psion_game_set_position()`, always the same as
    the engine's): the engine's setting is set once at start-up, and
    `psion_game_set_position()` follows it. The adapter's new game after
    a refused set-up, which passed "not strict" there, is
    `psion_game_new()`. Checked: `make check`, `make equiv`, `make
    integration`, `make validate`.
38. **The accessors are member access** *(2026-12-23)*. A field was
    reached through three layers: `POSV(x)`, then `psion_posv(x)`, then
    an inline function `psion_posv_()` of the part `PSION_POS(x)`. The
    functions are gone: `POSV(x)` is `&PSION_POS(x)->posv`, and
    `psion_o_board(x)` and the other arrays' names are
    `PSION_POS(x)->o_board` and so on; `PSION_POS()` and
    `PSION_SEARCH()` stay (`_Generic`: any part that holds the member).
    The call sites are unchanged: writing them all as member access
    (`eng->sr.pos.posv.balance`) would have changed about a thousand
    lines of Lang's code for little gain. Checked: `make check`, `make
    equiv`, `make integration`, `make validate`, the speed the same.
39. **No register names** *(2026-12-23)*. The engine's variables,
    fields and parameters named after the 8086's registers (`bx`, `cx`,
    `dl`, `dh`, `al`, `si`, `bp`, ...) are named for what they hold:
    `struct scan`'s fields (`step`, `score`, `kinds`, `weight`,
    `from`), `struct walk`'s `square` (was `slot`, which held a square)
    and `code`, `struct left`'s `residue` and make's `tried_left`, the
    table set-up's `mirrored`, `sixth` and `fifth`, and the locals of
    the generator, the sliders, the plies, the escapes, the attack test,
    the evaluation and set-up. Two dead stores in the sliders' generator
    went. Checked: `make check`, `make equiv`, the comparison with v4.6
    (only phase 34's promotion piece differs), `make integration`,
    `make validate`.
40. **Named piece codes and entry flags** *(2026-12-23)*. The piece
    code's bits (`vars_position.h`: `PIECE_SLIDES`, `PIECE_PAWN`,
    `PIECE_NOT_KING`, `PIECE_MOVED`, `PIECE_KIND`, and `is_pawn()`,
    `is_king()`, `is_unmoved_rook()`) and the move entry's flags
    (`vars_searcher.h`: `ENTRY_CHECK`, `ENTRY_TAKEABLE`,
    `ENTRY_MATTERS`, `ENTRY_DEEPER`, `ENTRY_PHASE`) are named where a
    literal stood for exactly that; no value changed. Masks that combine
    them in Lang's own ways (the threats' `0x70`, `0xF8`, the info word's
    bits in the evaluation) stay literal, with their comments. Checked:
    `make check`, `make equiv`, `make integration`, `make validate`.
41. **The interactive mode thinks a fixed time per move** *(2026-12-23)*.
    It played at Psion's level 3, whose seconds have run 300 times too
    fast since phase 27 (about 21 ms a move). Now Psion thinks a fixed
    time in real ms, 5 s or `--movetime MS`, at level Infinite, stopped
    by the adapter as for `go movetime`. The adapter sets no level but 11
    or Infinite; Lang's level code stays (the timed searches go through
    it). UCI play is unchanged. Checked: `make check`, `make equiv`,
    `make integration` (the interactive test times the replies), `make
    validate`.
42. **Lang's level code kept** *(2026-12-23)*. The levels other than 11
    and Infinite, level 0 and the levels of their own are not reached by
    the adapter (review a6) but stay, for experiments with Psion's own
    time management over a game; `engine.md` ("Paths the adapter does
    not reach") lists them, and what would fault (an even step).
43. **The port's tools archived** *(2026-12-23)*. The lifter
    (`tools/lift.py`, `x86.py`, `regsig.py`, `stackfx.py`, `codemap.py`),
    the coverage files (`validation/coverage.patch`,
    `coverage-search.txt`) and the address check
    (`tools/check_addresses.py`) served phases 1 to 8; they are at the
    tag `port-tools` and gone from main (review a11). `addresses.md` is
    frozen at that tag, and `make check` no longer checks it.
    `tools/extract.py` and `gendata.py` stay (`make data`).
44. **The engine's calls out carry a context** *(2026-12-23)*. The
    poll, make, move and notice were global functions the adapter
    defined (`psion_host_poll()`, `psion_host_make()`,
    `psion_host_move()`, `psion_notice()`), and the reports' handlers
    had no argument to tell engines apart (review c2). Now they are the
    callbacks of `struct psion_host`, set per engine with a `void *ctx`
    (`psion_set_host()`), and the reports get a context of their own
    (`psion_set_reports(eng, reports, ctx)`). Only `psion_fault()`,
    which ends the process, stays a global function. A unit test runs
    two engines in one process and checks each one's calls arrive with
    its own context. The call at each make is kept out of line
    (`report.c`): inlined into make it cost 2.5% of the speed; out of
    line the speed is the same. Checked: `make check`, `make equiv`,
    `make integration`, `make validate`, the speed.
45. **Lang's data as named tables** *(2026-12-24)*. `data.c` was one
    block of 8,928 bytes (`0360`..`263F`), read by Lang's offsets
    through `data8()`/`data16()`. `tools/gendata.py` now writes 18 named
    arrays (`data_lines`, `data_pieces`, `data_rows`, `data_book`, ...)
    and `data.h` with the names of the places in them as indices; the
    engine reads `data_lines[DATA_LINE_STEP + d]` and the like. An
    instrumented build recorded every read site's range over the
    equivalence sessions and the tests: each function reads from one
    table, so each read maps to one array. Tables Lang's layout
    interleaves stay one array (the search's budgets, plies' routines and
    level times; the pieces' and pins' rows; the slider steps). The
    pins' rows hold the sliders' and the knight's steps as an index in
    `data_steps` (Lang's: an address). The 330 bytes the engine never
    reads (mostly Psion's interface's: display, keys, start-up values the
    engine now sets) are left out. The comments carry no addresses;
    `docs/data-tables.md` (generated) maps each table and name to Lang's
    data segment. Checked: `make check`, `make equiv` (both modes the
    same), `make integration`, `make validate`, AddressSanitizer and
    UBSan over both equivalence sessions and the integration tests
    (each array has its own bounds now), the speed (the same).
46. **No interactive mode.** The program no longer plays moves typed
    without `uci` (phase 41's mode, with `--movetime`): too limited to be
    used. Every line of input is a UCI command, and the diagnostics of
    `--verbose` always go to stderr. The engine's `psion_game_play()` and
    `psion_game_play_found()` stay in its interface, unused by the
    adapter.
47. **The interface documented.** `docs/api.md` is a reference for
    programs that use the engine through `psion_engine.h`: squares and
    move words, each call, the callbacks, time, the book and faults.
    `tests/unit/example.c`, a minimal program using the interface alone
    (a search for a fixed number of nodes), is built and run by
    `make check`, which checks its move.
48. **Pieces as letters.** `psion_game_square()`, which gave Psion's
    code of a square's piece, is replaced by `psion_game_piece()`, which
    gives it as a FEN letter. It decodes the code by the bits that say
    what the piece does (vars_position.h), which also covers the codes a
    promoted piece has until it moves (D3h, 98h, E0h for Black). The
    adapter's `DecodeSquare()` and `DecodeSearchSquare()` and their tests
    are gone; the engine's unit test reads each promotion of both sides
    before and after the new piece moves.
49. **A setup like a FEN.** `struct psion_setup` has the castling rights
    (`PSION_CASTLE_*`) and an en passant square instead of `keep`. The
    engine chooses the squares that keep the start position's piece from
    the rights, as the adapter's `setup_squares()` did (psion-uci's way
    of typing a position into set-up mode), and sets up an en passant
    square as the position before the pawn's double step, then plays it
    (not reported to the host). The start position with all rights is a
    new game. The adapter's own bookkeeping still turns a FEN's en
    passant square into that move, so it passes none. The engine's unit
    test covers each right, a right without its rook, en passant for
    both sides, a square no pawn can use, squares that don't fit, and
    the start position.
50. **The position out.** `psion_game_get_position()` fills a
    `struct psion_setup` from the game: the pieces (decoded from their
    codes' bits), the side to move, the castling rights (a king and a
    rook that haven't moved), the en passant square (after a double step
    a pawn can take), and the plies (-1 if a set-up's were not known: the
    engine now keeps whether they were). It replaces `psion_game_piece()`.
    The adapter's check of the board after a set-up uses it. The engine's
    unit test covers each field, and positions set up and read back.
51. **Bug 5: a poll each iteration.** A search in which every root move
    repeats a position never polled, so at level Infinite nothing could
    stop it (psion-uci set level 11). The engine now polls at the end of
    an iteration that has not; no search changes. The adapter keeps its
    check every 1,024 makes: the strict info lines' node counts depend on
    it. `test_no_poll` in the engine's unit test stops a search from
    `poll` alone, and faults without the fix.
52. **A complete search ends.** Not strict, the search ends by itself
    once it has searched all it can: after an iteration that searched
    nothing below the root, or after the deepest step (1Bh), which at
    level Infinite Psion repeated for ever. `psion_game_search_end()`
    says why a search ended (book, stopped, time, complete). The adapter
    already holds a `bestmove` until `stop` or `ponderhit` when a
    search ends early under `go infinite` or `ponder`; under `go
    movetime` the move now comes at once. No search changes up to its
    end (`make equiv`, `make validate`). Tests: `test_search_end` in
    the engine's unit test, and `test_locked_pawn_ending` (`go movetime
    5000` answers within a second; `go infinite` waits for `stop`).
53. **One kind of move.** Every move the interface gives is now a
    `struct psion_move`, as the moves it is given are: the move found and
    the book's reply, the game's moves (`move` callback), the reported
    lines and fail highs, and the book walk's paths. The engine decodes
    Psion's words itself (`psion_engine/words.c`): a line by following it
    from the root position, kept as letters at the search's start. Only
    the `make` callback keeps Psion's word, a trace that `make equiv`
    compares. The adapter's own decoding and the example's are gone. No
    search changes (`make equiv`, `make validate`). Test:
    `test_moves_out` in the engine's unit test (castling, en passant,
    each promotion's bits, the game's moves, the search's move and line).
54. **Time modes instead of levels.** `psion_game_set_level()` and
    `psion_game_give_times()` gave way to four modes, each set by its own
    call and applied to Lang's level at each search's start: infinite
    (level Infinite), given (level 11 with the caller's times), per move
    (Psion's schedule over the game, as its levels 1 to 12, in ms and
    32 bits) and step (one iteration, Lang's level of its own; odd steps
    only). `psion_game_set_times()` is `psion_game_time_ponderhit()`. A
    new engine's mode is infinite. Level 0, the random move, is no
    longer reachable, and with it easy mode, which only widened its
    choice: `psion_game_set_easy()` is gone. The UCI program uses only
    infinite and given, as before: no search changes (`make equiv`,
    `make validate`). Test: `test_time_rules` covers the schedule at
    100 and 1000 ms a move, and the steps refused.
55. **No psion_game_start().** `psion_engine_new()` now sets the engine
    up for a new game itself (the board from scratch, the evaluation's
    tables, a new game and Psion's user's turn, as psion-uci starts), so
    the interface loses a call that had to come first, and once. No
    callback is set yet then, as before in the UCI program. No search
    changes (`make equiv`, `make validate`).
56. **The fault, a callback.** `psion_fault()`, the one function a program
    had to define, is now the `fault` member of `struct psion_host`, called
    with the engine's context; without it, or if it returns, the engine
    calls `abort()`. Lang's code reports a fault with what it has at hand
    (the engine, its searcher or its position), from which the engine is
    found. A host can leave with `longjmp()` and free that engine. The book
    walk, which has no engine, aborts. No search changes. Test:
    `test_fault_callback`.
57. **Bad arguments.** Random bad arguments to every call, under the
    address and undefined-behaviour sanitizers (16,000 rounds), found
    three gaps, now closed: a set-up refused was left half written, so
    the next search faulted or, with a white pawn on the 8th rank, read
    outside the board (now a new game from the start position);
    `psion_game_play_found()` after the game changed played a stale entry
    (the move found is now forgotten when the game changes); and
    `psion_game_time_step()` took steps beyond Psion's 1Bh, where its
    table of depth budgets wraps and the search went too deep (now odd
    steps 1..1Bh). No search changes (`make equiv`, `make validate`).
    Test: `test_bad_arguments` in the engine's unit test, 400 rounds, no
    fault.
58. **Illegal moves refused,** a bug of the port, not Psion's:
    `psion_game_play()` returned 1 for a move Lang's `make_move()` refused
    (one that leaves the king in check), leaving the game broken. Psion's
    own user's turn looked the move up among the moves the sub-search had
    found legal; the port's list of the user's moves has the illegal ones
    too. Now it returns 0 and the game stays as it was. No search changes.
    Test: `test_illegal_moves`.
59. **`psion_game_status()`:** Psion's idea of the game, as its game loop
    had it until phase 12: on, the side to move mated or stalemated (no
    legal move, `247A`/`248E`; told apart by the last move's check,
    `2490`), or drawn by its repetition and fifty-move tests (`240B`), in
    either mode. The moves are tried with Lang's make and unmake
    (`legal_move()` in `makemove.c`), without the `make` callback or the
    node count, so asking changes nothing. `api.md` warns that the draw
    isn't the rules'. No search changes. Test: `test_game_status`
    (mates played and set up, a stalemate, a check with an answer, a
    repetition, and the same searches with and without asking, both
    modes).
60. **The rules' draw for `psion_game_status()`,** not strict, on Psion's
    own test: its walk back through the game's moves stops where the
    castling or en passant rights were other (after a move that lost a
    right; one move after a double step that can be taken en passant:
    `repeat_floor`, `repeated_since()` in `repeat.c`), and the fifty moves
    are a halfmove clock reset only by a capture or a pawn move, from the
    new `struct psion_setup` field `halfmoves` (a FEN's clock). A mate
    stands on the hundredth half-move. No search reads either: `make
    equiv`, `make validate` the same. Strict stays Psion's. Insufficient
    material stays the caller's. The adapter fills `halfmoves`, but still
    decides the end of the game itself. Test: `test_rules_draw`.
61. **Insufficient material in `psion_game_status()`,** not strict: kings
    only, or with a single knight or bishop, or with bishops only, all on
    squares of one colour (`insufficient_material()` in `game.c`, as the
    adapter's). The draw is then by the rules in full; `api.md`'s warning
    goes. No search changes. Test: `test_material_draw`.
62. **The adapter ends games with `psion_game_status()`,** in both modes;
    its own rules go (`GameOver()`, `GameEnd()` and their material test
    in `chess.cpp`, with their tests in `test_chess.cpp`, about 90 lines).
    The call's draw gives its reason (`PSION_GAME_REPETITION`, `_FIFTY`,
    `_MATERIAL` instead of one `PSION_GAME_DRAWN`), for the adapter's
    messages; with `--strict` they stay "Psion shows DRAW". Two fixes on
    the way: the trial moves leave the count of the board's writes of 0
    as it was (psion-uci's node count with `--strict`, which they had
    changed by one), and a FEN whose halfmove clock is already 100 is a
    draw before any move. The adapter's tests of the draws are now the
    engine's (`test_rules_draw_cases`); one differs: after 1.e4 e5 the
    en passant square does not count (no pawn can take), so the
    adapter's rules missed a repetition there, which the engine's find.
    `make equiv` and `make validate` the same.
63. **The halfmove clock in both modes.** `psion_game_get_position()`'s
    `halfmoves` was counted on only when not strict; strict it stayed the
    set-up's. Now the rules' clock is kept in both modes (strict, Psion's
    own count still decides its draw). No search reads it. Test: in
    `test_rules_draw`.
64. **Playing on at a draw** (bug 8, `docs/bugs.md`), not strict: the UCI
    program says a draw by the rules (`info string Game over (...)`) and
    then searches and plays a move, instead of `bestmove 0000`, for GUIs
    that leave a draw to a claim; `bestmove 0000` only after a mate or a
    stalemate. Strict as psion-uci. `make equiv` (default) gains the two
    searches of its drawn positions (31 searches; the other 29 the same,
    make by make), so `tests/equiv-default.expected` was written again;
    strict the same. UCI tests updated. The message at such a draw is
    `info string Draw by the rules (...)`, since the game goes on;
    `Game over (...)` stays for a mate or a stalemate, and with
    `--strict` for Psion's draw.
65. **Legal lines.** The engine's reported lines were said to go on with
    moves left from earlier searches (psion-uci read Lang's lines out of
    the 8086 program's memory). In the port they don't: Lang's search
    clears the next ply's line whenever a move is scored without a search
    below it. Checked: self-play at steps 9, B and D in both modes, 9,733
    lines, each played out after the game on a second engine (which
    refuses illegal moves) and checked by the adapter's `CheckPv()`: none
    illegal. `api.md` and the header now say the line is legal; the unit
    test `test_legal_lines` plays out every line of 3 games of 40 plies
    at step 7 in both modes (and fails when a line is corrupted).
66. **The adapter without rules of its own.** Its move generator and
    legality test (`piece_can_move()`, `attacked()`, `in_check()`,
    `legal_move()`, `has_legal_move()`, the rules in the line check) are
    gone: the GUI's moves, `searchmoves`, a FEN's checks (the side not to
    move in check, the position before an en passant double step) and the
    book's position keys are played out on an engine of the adapter's own
    (`rules_engine()` in `chess.cpp`, not strict; a new engine is). The
    messages are the same ("Illegal move ... (checkmate)", "Invalid
    FEN"). By default the `info` lines are the engine's as they are
    (phase 65), so the long-line cut and the line check go; with
    `--strict` the line is still played out, on that engine from the
    search's root (`psion_game_get_position()`), to guess the promotions'
    pieces as psion-uci. The engine now refuses a promotion without its
    piece (Q, R, B or N) and a piece on another move (`user_entry()`),
    which the adapter's rules refused before. `test_chess` links the
    engine. Checked: `make check` (also under Wine), both equivalence
    checks the same, `make integration`, `make validate`.
67. **The promotions' pieces with `--strict` too.** psion-uci guessed a
    promotion's piece in Psion's lines (the first of q, n, r, b with which
    the rest of the line works), since the display does not show it; the
    adapter did the same with `--strict`. Now the `info` lines show the
    engine's piece in both modes, and `CheckPv()`, `CorrectPromotion()`
    and the playing out of lines are gone. `make equiv` (strict) compares
    with psion-uci's output and allows a different piece only where the
    guess was not the only piece that works (`same_but_guess()`, asking
    the program which are legal); in its session one such line,
    `g2g1q` guessed, `g2g1n` Psion's. `make validate` the same.
68. **The adapter's last chess knowledge.** It parses only a FEN's
    syntax: whether the engine can set it up ("Invalid FEN"), the
    castling rights its kings and rooks allow, and whether its en passant
    square counts are the engine's. The square goes to the engine
    (`StartPosition::ep`), which since phase 49 sets up the position
    before the double step and plays it, as psion-uci did, in both modes;
    the adapter's own conversion is gone, and the book after a FEN looks
    up the FEN's position alone. The board (the check after a set-up, the
    random number's) comes from the rules engine (`BoardAfter()`), so the
    adapter's `make_move()` is gone. The message "This en passant position
    cannot be set up" is now "Invalid FEN".

    And, found on the way (a remark of the user's): an en passant right
    counted for the rules' repetition whenever a pawn stood beside the
    double-stepped one, even when the capture is not legal (the pawn
    pinned). Now only when it is (`en_passant_legal()` in `game.c`, with
    `legal_move()`), as FIDE 9.2.3 has it; not strict only. Test: in
    `test_rules_draw_cases` (the pawn pinned or free, after moves and
    from a FEN), which fails without the fix.

    Checked: `make check` (also under Wine), both equivalence checks the
    same (the session has three FENs with an en passant square),
    `make integration`, `make validate`.
69. **Wrong input refused, not corrected.** `psion_game_set_position()`
    returns -1 (a new game) for `n` below 0, `plies` below -1,
    `halfmoves` below 0, or `castling` bits beyond the four rights;
    `psion_game_search_moves()` returns 0 and keeps the search moves for
    `n` below 0 or above `PSION_SEARCH_MOVES_MAX` (it used to take that as
    no search moves: an unrestricted search). The exceptions, as most
    engines have them: a castling right without its king and rook, and an
    en passant square no pawn can take, are dropped. Huge counts are
    accepted and saturate at `INT_MAX` (the halfmove clock after a move,
    `psion_game_get_position()`'s plies) instead of overflowing. The UCI
    program sends none of these, so neither mode's play changes. Test:
    `test_wrong_input`. Checked: `make check` (also under Wine), both
    equivalence checks the same, `make integration`, `make validate`.

Not fixed: Chess960; the even depths; the score's resolution; the depth
reported for the iterations with two extra plies; the maximum depth (it
is Psion's strength); `go movetime` at the level *Infinite* (it searches
about the time asked for, as it should).

## After phase 8

The docs were split (2026-12-16): those of the porting process (this
plan, the code map, the lifter, the harness, the stack use and the data
map) are in `docs/porting/`; the engine as it is is described in
[engine.md](../engine.md), with [uci.md](../uci.md),
[strength.md](../strength.md) and [bugs.md](../bugs.md).

## Open questions

- Whether anything in the search depends on the clock other than
  stopping (`5A7C` is the time of the search).
- See also the open questions in [code-map.md](code-map.md).
