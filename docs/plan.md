# Plan

The approach: first translate the engine mechanically into C that is
exact by construction ("lifting"), check it against psion-uci, and only
then rewrite it into readable C, routine by routine, re-checking after
each step.

## What is ported

The engine is in `Chess2.ovl`, an MZ image (512-byte header, 60
relocations). Under psion-uci its code is at `0259:0000` (image offset
`0910`, 36 KB) and its data at `0B2E:0000` (image offset `9660`, 39 KB).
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

## Phases

1. **Code map.** A recursive disassembler from the known entry points,
   which also follows the call tables (`5A92`, `6720`). It lists every
   routine reached, with its callers, and marks engine and interface
   code. Output: `docs/code-map.md`.
2. **Lifter.** `tools/lift.py`: a decoder for the 8086 instructions
   used, which emits C for the engine routines. The C works on a model
   of the machine: the registers, the flags (computed lazily), and a
   64 KB data segment, which also holds the stack. The stack has to be
   emulated exactly, because make and unmake keep undo data on it and
   store their return address at `5A4C`. A `ret` returns through a
   switch over the known return addresses. The data segment starts as
   a copy of Chess2.ovl's data, which is read at run time, not compiled
   in.
3. **Harness.** A small C driver that starts a game, plays moves with
   Psion's own routine, runs a search to a given iteration, and prints
   each line (iteration, nodes, score, PV) in the same form as
   psion-uci's `info` lines.
4. **Validation.** `tests/compare.py` runs the same positions (given as
   moves from the start position) through psion-uci and through the
   port, and compares iteration by iteration. psion-uci's node count is
   the number of makes, which the port counts the same way. If the
   lines differ, a make-by-make trace locates the first difference: a
   tracing patch for psion-uci, kept in this repository under
   `validation/`, is applied to a separate checkout and never to
   psion-uci itself.
5. **UCI.** A UCI front end in C (time management, pondering, `go`
   variants), reusing ideas from psion-uci's `chess.cpp` but not
   DOSBox.
6. **Refactoring.** Rewrite the lifted routines into readable C
   (structs for the board and piece list, named variables instead of
   data offsets), keeping the comparison exact after each step. At the
   end the machine model is gone.

## Open questions

- Which routine plays a game move, and which one sets up a search.
- Whether anything in the search depends on the clock other than
  stopping (`5A7C` is the time of the search).
- How much of the code segment is reached from the engine's entry
  points at all.
