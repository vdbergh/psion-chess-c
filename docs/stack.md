# How Lang's code uses the stack

Phase 6b (see [plan.md](plan.md)) turns the lifted routines into
readable C. That is straightforward for the routines that only call and
return. The others use the 8086 stack directly, and each way they do so
needs its own C form. This note lists those ways, where they occur and
what they could become. It was made with `tools/stackfx.py` and by
reading the code at the places the tool points to.

## The tool

`tools/stackfx.py [routine ...]` follows each routine's stack
symbolically from its entry, where SP points at the return address
(offset 0). The values it tracks are:
- the return address (`RA`);
- the words of the caller's stack (`IN+q`);
- constants;
- stack addresses (`SP+o`).

It follows them through the registers, the stack slots and memory at
fixed addresses (such as `5A4C`).

Each way out of a routine is an *exit*: the value control goes to and
where SP lands. At a call, the callee's exits are carried into the
caller. Paths with different stack depths are followed separately (up to
40 depths per instruction).

The tool also reports:
- slots of the caller's stack that a routine reads or writes;
- switches of SP to another stack;
- indirect jumps and calls it cannot follow.

Limits:
- It assumes that writes through other registers don't hit the stack
  or the cells it tracks.
- It assumes that indirect calls return plainly.
- A loop that pushes without bound (make's undo records) shows up as a
  range of depths in steps of the record size.

Result: 136 of the 207 routines only return plainly, and 95 are clean
in the sense of `tools/regsig.py` (which is stricter: no host calls, no
indirect transfers).

## The patterns

### 1. Move lists built with push (move generator)

`30B0`..`33D8`.
1. The generator takes the current ply's move-list pointer from the
   table at `7076` + ply, keeps SP at `6FE`, and points SP at the list
   (`xchg sp,ax`, `30BE`).
2. It pushes each move as two words (a move and a word for the score).
   `312D` and `32DC` are helpers that run on that stack: the `call`
   puts the return address into the list, and the helper pops it into
   DI, pushes the move and does `jmp di`.
3. At the end (`33CA`) it pushes a terminating zero, takes SP back from
   `6FE`, and stores where the list ends.

**In C:** a pointer into the move list, `*--p = move;`, with the
helpers as ordinary functions that take the pointer. This involves no
real stack, so it can be done on its own. The list's layout (4-byte
entries, filled downwards, ending in 0) stays the same, because the
search reads it (`sub si,4` at `0DAA`).

### 2. Threaded piece lists (evaluation, attack updates)

`2974`/`298C` start a side's pieces:
1. They load SI from `5A48` or `5A4A` (the first piece of each side's
   list) and `lodsw; jmp ax`.
2. Each list entry starts with the address of the handler for that
   piece's type (from the table at `073E`).
3. Each handler deals with its piece (a slider scans its rays,
   `2E2E`..`2F6F`) and ends with the same `lodsw; jmp ax`, Forth's
   `NEXT`. So the list is a threaded-code program.

Make and unmake keep the start pointers up to date (`1D47`, `204A`).
This accounts for most of the hot routines that are not clean: `2974`,
`298C`, `2993`..`2A3B`, `2B1E`/`2B62`, `2E2E`..`2F7C`,
`3146`..`3213`.

**In C:** a loop over the list,
`for (p = start; ; p += n) if (handler[p->type](p)) break;` or a
`switch` on the piece type. Before converting, the way the list ends
must be found: the last handler, or the word pushed at `2984`.

### 3. Make and unmake: undo blocks on the caller's stack

Make, `1C5C`:
1. It pops its return address into `5A4C` and pushes the word at
   `5A42`.
2. For each square it changes, it pushes a 6-byte undo record: a flag
   word, the square's old contents and the square's address. The flag
   is 0, except that the bottom record's flag is the saved `5A42`.
3. It returns through `jmp [5A4C]`, leaving the block on the caller's
   stack.

Unmake, `1FB8`:
1. It pops records (address, old contents, flag) and restores each
   square.
2. It stops at the first flag that is not 0 (the saved `5A42`), writes
   it back and returns through `[5A4C]`.

So the end of the block is marked by `5A42` being non-zero. It is
never 0: set-up (`3428`..`34FE`) starts BP at `8000h` and adds each
piece's value from the table at `0744`, stores the sum at `5A42`
(`3470`), and make subtracts captured values (`1CB2`). So `5A42` is a
balance biased by `8000h`, which could be 0 only at a balance of
−32768.

**In C:** an explicit undo stack: `push_undo(addr, old)` per square,
with a mark per move, and unmake pops back to the mark. This can only
change together with pattern 4, because the search's frames lie between
the undo blocks on the same stack.

### 4. The search's frames

The search (`0D92`..`174A`) is iterative and keeps its recursion on the
8086 stack:

1. **The move loop (`0DAA`).** It walks the ply's move list backwards
   (`sub si,4`). For each move it calls make, which leaves its undo
   block on the stack. Then it calls the ply's routine through the
   table at `5A92` + ply (`call [di]` at `0DC1`, `151E`; `call ax` at
   `155B`).
2. **Going down a ply.** The ply's routine does not return. It pushes
   a frame and jumps back into the loop (`0D92`: `push si; push di;
   jmp 0DAA`). The frame holds the parent's position in its move list
   and other values. The return address of the `call [di]` stays under
   it.
3. **Going back up.** At `147A`..`1481` and `14DA`..`14E1` the loop
   pops the frame:
   - two words go to `5A6E` (where the adapter reads the move being
     searched);
   - SI is restored, and the word at `714C`.

   Then it calls unmake and goes on with the parent's moves.
4. **Cutoffs.** They drop parts of a frame: `add sp,6` (`0D9C`), and
   `inc sp; inc sp` (`114A`).
5. **Returns with data on the stack** (`10E6`, `10EE`, `12CB`,
   `1465`) pass results to the frame below.

So for each ply, the machine stack holds an undo block, a frame and a
return address.

**In C:** first (a), an explicit stack of ply records, which stays
iterative and keeps Lang's per-ply routine table:

```c
struct ply {
    move_entry *next;     /* SI: position in the parent's move list */
    ...                   /* the other words of the frame */
    undo_mark undo;       /* where this ply's undo block starts */
};
```

Going down becomes `++ply`, going back up becomes `--ply` and unmake to
the mark, and a cutoff drops fields. Later, perhaps (b), a recursive
search.

**The frame.** Going down a ply (`12F4`..`1305`) pushes four words:
1. `714C`, the remaining depth budget. Right after the push it is
   reduced by 1 or 2, depending on the move (`test dh,0A0h`, `1306`):
   an extension rule.
2. SI, the position in the parent's move list.
3. `5A6E` and `5A70`. The current move's list entry is then copied into
   them, and the adapter reads the move being searched from there.

Going back up (`147A`..`1481`, `14DA`..`14E1`) pops them in reverse.
So:

```c
struct ply {
    uint16_t cur[2];      /* 5A6E, 5A70: the move being searched */
    move_entry *next;     /* SI: position in the parent's move list */
    uint16_t budget;      /* 714C: depth budget */
    undo_mark undo;       /* where this ply's undo block starts */
};
```

To be added: the other words that some paths keep around a ply's
routine, such as BP pushed at `13D1` before `call [di]`, and the return
address of that call. The paths that drop part of a frame (`0D9C`,
`114A`) show which words they are.

**The per-ply routines.** The table at `5A94` holds a routine for each
ply. At the start of each iteration, `195B` builds it from the
iteration counter `5A67`, out of two sequences at DS `0424` and `044E`:
- `1919, 18FC, 1895, 1778, 186D, 175A, 1796`;
- `1633, 1934, 18DA, 1821, 186D, 1778, 175A, 1796`;

with `1633` (evaluate and return) where the sequence runs out. In
iterations whose counter has its low two bits clear, it uses another
scheme: `163A` for a number of plies, then `1706` and `1754`. Each
routine starts with `call 2974`, the threaded evaluation (pattern 2).
The entry + 3, used at `155B`, skips that evaluation. Then each routine
compares the evaluation with its own margins (`2C` in `1919`, `17` and
`40` in `18FC`, `60` in `1934`, `08` in `18DA`) to decide whether to
stop, prune or go on. This is Lang's selective search, ply by ply. In C
it becomes a table of per-ply functions, or a `switch` on the routine,
indexed by the ply.

### 5. Returning past the caller, and jumps to constants

- `2B4D` and `2B62` pop a word and return, so they go back to their
  caller's caller (exit: "the word at caller's SP+0").
- `2A3B` pushes a constant (`2B29`) and returns to it.

**In C:** return a flag that the caller acts on, or a direct call.

### 6. The game loop resets SP

`mov sp,947C` at `2420`, `26EB` and `2818` restarts the game loop with
an empty stack, like a `longjmp` (new game, take-back, abort). The
adapter already drives the game loop through stop points, so in C this
becomes a return to the adapter, or a restart of the loop. It is
outside the engine core, and the C port could keep it as it is.

## Order for phase 6b

- **Can be done alone:** patterns 1, 2 and 5, and the 95 clean
  routines. They use no stack across routine boundaries, so the
  make-by-make validation stays exact.
- **Must change together:** patterns 3 and 4, make, unmake and the
  search's frames, because they share the machine stack. The
  validation must then leave out the stack's memory (around `947C`
  downwards) and compare the undo data and frames by their meaning.
- **Last, or never:** pattern 6.
