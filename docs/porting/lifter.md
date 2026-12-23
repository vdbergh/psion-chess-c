# The lifter

> **History.** The lifted code (`psion_engine/lifted.c`) was retired in phase 8 (2026-12-15, see
> [plan.md](plan.md)): no translated code is left in the repository, and `make lift` is gone (`make data` generates the engine's data). This note describes how the port was made and
> checked up to then; the files it names are in the git history; the tools (`tools/lift.py`,
> `stackfx.py`, `regsig.py`, `x86.py`, `codemap.py`) are at the tag `port-tools`.

`tools/lift.py` translates the engine's code (see
[code-map.md](code-map.md)) into C: `psion_engine/lifted.c`, regenerated with
`make lift`. This note describes the translation and how it was checked.

## Translation

- **Which code.** The engine's instructions are found as in the code map:
  a recursive trace from `0000`, plus the addresses that executed in
  the coverage run, plus every entry of the engine's tables of code
  addresses (`codemap.table_seeds`):
  - the piece-type table at `073E` (handlers per piece code & `B8`);
  - the per-ply routines (`03F0`..`047F`, and each + 3, called at
    `155B`);
  - the key tables at `0682` and `06BF`;
  - immediates loaded into registers that point to engine code.

  Without these, code that the coverage run did not execute (most key
  handlers, the per-ply routines of the d = 1 iterations, which come
  only in searches with a clock) would be missing, and the engine would
  stop with "unknown host address" when it got there.
- **Routines.** Each routine of Lang's code becomes a C function
  `f_xxxx`, named after its entry, with every instruction a label
  `L_xxxx` and its assembly in a comment. The entries are the targets of
  direct calls. Code that no entry reaches without following calls (it
  is reached only by indirect jumps or calls) becomes an entry too. That
  gives 207 routines for the 7,055 instructions. A routine's body is the
  code its entry reaches by jumps and fall-through, and reaching another
  entry is a tail call. Code shared by several routines is translated
  into each of them: 15,520 instructions in all. The registers and flags
  are local variables of each function, so the compiler can keep them
  in machine registers. At a call, all of them go through a `struct
  psion_regs`. `--flat` gives the first version instead: one function
  with a label per instruction, whose returns go through a `switch` over
  all addresses.
- **Signatures.** `tools/regsig.py` finds, for each instruction, the
  registers and flags it reads and writes. A write to AL or AH counts as
  a read and a write of AX. For each routine it finds whether it is
  clean: a plain routine whose stack depth is the same on every path,
  which returns at the depth it was called with and only calls clean
  routines, with no indirect jumps or calls, host calls, stop points or
  trace hooks. A clean routine always returns to its caller. Of the 207
  routines, 95 are clean. For these the analysis also gives:
  - *touches*: the registers and flags the routine and its callees may
    read or write;
  - *in*: those it may read before writing them;
  - *out*: those it may write that a caller may read afterwards.

  A clean routine passes only what it touches, which is exact because
  nothing else sees its registers. The others pass all of them. Each
  function has a comment with its signature, or with the reasons why it
  is not clean and where they occur. These comments are the starting
  point for phase 6b. The hot routines are not clean, so this saves no
  measurable time: the board updates and ray scans end with a jump
  through a table, make returns through `[5A4C]`, and the search keeps
  its frames on the stack.
- **Routines rewritten by hand** (phase 6b). `HANDWRITTEN` in
  `tools/lift.py` maps a routine's entry to a C function in `psion_engine/`
  (declared in `psion_engine/handwritten.h`). The function takes the
  registers in a `struct psion_regs`, leaves memory and the registers
  as the lifted routine would, and returns the address its `ret` pops.
  The lifted routine is still generated, as `f_xxxx_lifted`:
  - `f_xxxx` calls the hand-written function, except for an entry in
    the middle of the routine, which goes to the lifted version;
  - with `-DPSION_CHECK_HANDWRITTEN` (`make handcheck`), `f_xxxx` runs
    both from the same state, compares memory and the registers, and
    stops the program at the first difference. The
    reference run is lifted code only: a hand-written routine reached
    from it runs its lifted version, and one reached from the
    hand-written run runs its hand-written version, both unchecked,
    since they are part of what is compared. So the checks do not nest,
    and `tests/handcheck.py` takes about 10 seconds. The check needs
    `-DPSION_ACCESS` (as `make handcheck` builds it): it also compares
    how each byte was first accessed in the two runs, and the accesses
    list the bytes each run touched, with their values before it, so
    that only those are restored and compared (all of the engine's
    accesses go through `psion_rb()` and the like; a host call in a
    checked routine stops the program). (Until 2026-12-14 the
    adapter's write watch replaced Psion's time targets, `5A78` and
    `5A7A`, once per search, and the check saved and restored that
    state around the lifted run; the engine now reports those writes
    itself, from code that is not checked call by call.)

  `make handdiff RECORDINGS=DIR` (`tests/handdiff.sh`) checks whole
  searches: it replays the searches that `make validate` recorded
  (its `replay` directory) with the harness twice, with the
  hand-written routines and with their lifted versions only (the
  harness's build has a switch, `psion_lifted_only`, set from
  `$PSION_LIFTED_ONLY`), and compares the registers and a hash of all
  of memory at every make. It covers what the check of each call
  cannot: routines whose calls reach the clock or the keyboard (the
  search). It replays the recordings in parallel and keeps the lifted
  code's logs with them (`--fresh` to recompute them after a change to
  the lifter): seconds. The logs end at the last make; so each replay
  with the hand-written code must also end as the recording did (the
  registers and memory, filtered as in `make validate`): the game loop
  after the search reads registers that make and unmake leave.

  The harness's build counts the entries of the lifted functions: with
  `$PSION_LIFTED_COVERAGE` set to a file, `psion-harness replay` writes
  them there at exit (an entry, "lifted" for the lifted body of a
  routine rewritten by hand or "only", and the count): what of the
  lifted code still runs.

  `make nodes` (`tests/nodes.py`) searches six positions to depth 7
  with the UCI program and compares the node counts with
  `tests/nodes.expected` (a book move, castling and en passant,
  promotions, tactics, an ending): seconds.

  `make quick` runs the build, `make handcheck`, `make handdiff` and
  `make nodes`, the checks for each change; `make validate` and
  `make integration` are the full ones.

  A hook of `--trace` (`psion_trace()`, for the adapter) at the entry
  of a hand-written routine is called by its wrapper before the
  hand-written version, and by the lifted body for the lifted one,
  once per call either way; it is left out inside the check's two runs
  (the adapter may run Psion's clock from it).

  A hand-written routine does not use the machine stack for its return
  address: where Lang's code returns, its C function returns `HAND_RET`.
  When lifted code calls it, the wrapper takes the return address off
  the stack first and gives it back after (`call_hand`). Hand-written
  code calls a routine with `psion_call(entry, ret, r)`: a hand-written
  one directly (with its hook and, in the check build, its check, in
  which the lifted run alone gets a return address pushed), a lifted one
  with `ret` pushed. The check leaves out the stack from the return
  address down (`300h` bytes): what the two versions leave there is dead
  after the return, and differs.

  A hand-written routine is one of three kinds:
  - **"ret"**, a routine that returns (`HAND_RET`).
  - **"search"**, a part of the search, not checked call by call (its
    calls reach the clock and the keyboard; `make handdiff` compares
    whole searches); a non-local exit returns `HAND_JUMP` | the target,
    where the lifted code goes on.
  - **"jump"**, a handler of the threaded code that ends with an
    indirect jump (`lodsw; jmp ax`). Its C function returns
    `HAND_JUMP` | the target, and `f_xxxx` makes the jump as the lifted
    code would. For the check, the lifted version is called with
    `cont` = `HAND_STOP`, so that it returns at its indirect jump too
    and both are compared at the same point. Otherwise each check would
    run the rest of the thread twice, and the checks nested inside it
    would multiply that.
- **Memory** is the machine model's 64 KB data segment
  (`machine/machine.h`). The engine uses no segment registers or
  overrides, and SS = ES = DS, so every address is an offset into that
  segment, with 16-bit wrap-around. The stack lives there too, exactly
  as in Psion: make and unmake keep undo data on it and return through
  `jmp [5A4C]`, and the move generator points SP at the move lists and
  pushes the moves.
- **Control flow.**
  - A direct jump or branch is a `goto`.
  - A call pushes the return address on the emulated stack, as in
    Psion, and calls the function. Its `ret` pops an address and
    returns it. The caller goes on if that is its own return address.
    Otherwise it passes the address up unchanged.
  - An indirect jump (`jmp ax`, `jmp [5A4C]`) to the address the caller
    waits for (`cont`, passed down) returns it. Any other indirect jump,
    and any indirect call (`call [di]` through the per-ply table), goes
    through `enter()`, which starts the routine that owns the address
    at that label.
  - An address that no frame goes on from (a routine that returns two
    levels up, or the stack reset by the game loop) reaches the loop in
    `run()`, which starts it with `enter()`. `psion_engine_call()`
    pushes the return address `FFFF`, and returns when it comes back.

  This is exact whatever Lang's code does with the stack. A frame holds
  only the address to go on from, and all the registers, SP too, come
  from the machine state, so going on in any frame that waits for an
  address is the same as jumping there. It is also needed: 49 of the
  207 routines are not plain call/return routines. They pop their
  return address (make, `1C5C`, keeps it at `5A4C` and jumps back
  through it), return with data left on the stack, keep the search's
  frames on the stack (`0D92`..`174A`), jump through tables (`jmp ax`,
  `jmp di`, `jmp [si]` in the move generator and evaluation,
  `2974`..`3325`), or reset SP (`mov sp,947C` in the game loop).
- **Host calls.** A call or jump to an address outside the engine (the
  stubs at `3510`..`361A`) stores the registers in a `struct
  psion_regs`, calls `psion_host_call()` (implemented in `adapter/`),
  and reloads them. A jump to a stub then returns, as the stub would.
- **Flags.** The engine reads only CF, ZF, SF and PF (the conditional
  jumps are je/jne, js/jns, jb/jae/jbe/ja, jp/jnp, loop, jcxz), plus
  the direction flag. OF and AF are not modelled. Each instruction sets
  its flags at once. The compiler drops the assignments that are never
  read.
- **Undefined cases follow DOSBox**, the reference:
  - after `mul`, ZF is set from the low half of the result, CF from
    the high half, and SF and PF are left alone;
  - shift and rotate counts are masked to 5 bits;
  - a rotate changes only CF;
  - `div` leaves the flags alone. A division fault (which in Psion
    would raise interrupt 0) calls `psion_fault()`.
- **Stop points.** `--stops` gives some instructions of the game loop
  a check, so that `psion_engine_run()` can stop there (see
  [harness.md](harness.md)). `psion_engine_call()` pushes a return
  address `FFFF` and runs a routine until it returns there;
  `psion_engine_run()` pushes nothing and goes on from where the engine
  was. Each stop point has a bit, in the generated `psion_engine/psion_stops.h`.
- **Trace hooks.** `--trace` (default `1C5C`, make, and `0C26`, where a
  move is recorded in the game) gives
  those instructions a call of `psion_trace()`, compiled in only with
  `-DPSION_TRACE`.

## Validation

`tests/replay.sh tests/positions.uci` records searches with the
reference and replays them with the lifted engine:

- **The reference** is psion-uci with `validation/reference.patch`,
  built in `ref/psion-uci` (a separate clone, so psion-uci itself is
  not touched), on DOSBox's normal core. With `$PSION_SNAP` set, it
  writes:
  - the data segment and the registers just before Psion's call of the
    search (`244A`: `call 0FFD`) and just after it (`244D`);
  - the move of every make (DX at `1C5C`);
  - the keyboard polls at which the clock (`0B7B`, from the timer
    interrupt) ran, the level changed, or the MOVE-NOW key came in.
- **The harness** (`build/psion-harness replay`) loads the "before"
  snapshot and calls `0FFD`. At each poll it sets the level and runs
  the lifted clock routine as recorded (as the interrupt would: on the
  engine's stack, with all registers kept). At the recorded poll it
  returns the MOVE-NOW key. It checks each make against the recording,
  and at the end it compares the registers and the data segment with
  the "after" snapshot.

The key and the level: psion-uci stops a search by pressing `m` and
writing level 11 (`0B`) into `725A`, so that a search that never
reaches the poll still ends. Psion's code maps the key to `M`, which
the engine compares with its MOVE-NOW key at `403D`. Everything after
the poll, including the engine's own handling of the key, runs in the
lifted code.

Result (2026-12-12): six searches of 2 to 6 s replayed exactly:

| Position | Makes |
|---|---|
| 1.a4 h5 | 87,258 |
| Kiwipete-like middlegame | 266,892 |
| Pawn race with promotions | 406,016 |
| Locked pawn ending | 534,528 |
| WAC.001 | 17,203 |
| Mate in one | 41 |

For each, every make has the same move in the same order, the live
registers after the search are the same, and the data segment after the search is
the same, apart from areas outside the engine's state, which
`tests/filter_diffs.py` leaves out:

- Psion's runtime and keyboard data (`0100`..`03FF`);
- display text and data (`5140`..`515F`, `5910`..`592F`);
- the move lists and the stack below SP (`8000`..`947B`), where DOSBox
  takes its timer interrupts (also while the move generator has SP in
  the lists);
- the clock count (`5A7C`, `7268`): the port runs the clock at polls,
  DOSBox at any instruction, and the search saves and restores `5A7C`
  around a routine that polls, so the two can lose a tick differently.
  At level *Infinite* the search does not read the clock.

Of the registers after the search, only those the game loop reads at
`244D` before it writes them are compared (since 2026-12-14): AX, SI,
SP, ZF and DF. The others are dead there, and the hand-written code
need not leave the values Lang's code leaves in them.

Speed: the lifted engine, with the trace hooks, made 1.3M makes/s in
the middlegame and 4.6M/s in the pawn ending on this machine (gcc -O2).
psion-uci makes about 130 to 150K nodes/s on DOSBox's recompiler.

The routines as functions (2026-12-13) are about 1.19 times as fast
as the single function, in the UCI program: 836K against 704K nodes/s
in a 27M-node search from a middlegame position, with the same nodes and
line. A sampling profile of the single function showed:
- 12% of the time going to the one indirect jump that all the returns
  shared;
- the registers kept on the stack, because the function was too large
  for the compiler to keep them in machine registers.

With functions, 77% of the time is in the lifted routines, 20% in the
adapter's write watch (`psion_watch()`, for the analysis output; since
replaced by the engine's own reports, see uci.md) and 2% in `enter()`.

## Not yet checked

- The display stubs leave the flags as the engine had them, whereas in
  Psion they are what Psion's C code left. No difference showed, so the
  engine does not seem to read the flags after these calls, but this
  is not proved.
- The ignored area `8000`..`947B` could hide a difference in a move
  list. A make sequence that matches makes that unlikely.
- Pondering (the call of `0FFD` at `252F`) and set-up mode. Searches
  that end by themselves (a mate, the book) and the code outside the
  search (playing moves, the game loop) are checked by the self-play
  games in [harness.md](harness.md).
