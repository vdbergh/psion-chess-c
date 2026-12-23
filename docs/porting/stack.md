# How Lang's code uses the stack

> **History.** The lifted code and the checks against it were retired in phase 8 (2026-12-15, see
> [plan.md](plan.md)): the C code keeps the stack layout described here only where it still takes Lang's registers. This note describes how the port was made and
> checked up to then; the files it names are in the git history; the tools (`tools/lift.py`,
> `stackfx.py`, `regsig.py`, `x86.py`, `codemap.py`) are at the tag `port-tools`.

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

`30B0`..`33D8`, called by the iteration driver (`100F`, `1038`), the
game loop (`24BF`), and the search (`13FF`, at `30B4`).

1. **Entry.** `30B0` clears BP and `6FC`. These are two moves to
   leave out: the search enters at `30B4` with them set, to generate
   the moves it has not tried yet. SI points at the ply's word in the
   table at `7076` + ply. `lodsw` reads the base of the ply's move
   list, and the address of the next ply's word is pushed. Then
   `xchg sp,ax` (`30BE`) points SP at the list, and the old SP is kept
   at `6FE`.
2. **En passant first** (`30ED`..`3127`). If the last move (`5A6E`) was
   a pawn's double step, it pushes the en-passant captures through the
   helper `312D`.
3. **The thread.** It runs the side's move-generation words
   (`[slot+20]`, pattern 2) with `lodsw; jmp ax`. A slider (`3146`,
   `314B`, `3153`) walks each of its directions (tables at
   `0717`..`071B`) and pushes each move as two words, unless it is one
   of the moves to leave out:
   - `push dx`: the target square's contents, 0 if empty;
   - `push ax`: from (AH) and to (AL).
4. **Helpers on the list's stack.** `312D` (en passant) and `32DC`
   (up to four moves that differ in AH, the first with `20h` in its
   info word: apparently the promotions) are called
   while SP points into the list. The `call` puts the return address
   there, and the helper pops it into DI, pushes the moves, and
   returns with `jmp di`.
5. **The end.** The king's handler comes last (`3320`/`3325`). It
   pushes castling and king moves, then the terminating entry:
   `push cx; push cx` with CX = 0 (`33CA`). It takes SP back from
   `6FE` (`33CC`), pops the address of the next ply's word into DI,
   and stores the list's end there (`stosw`, `33D1`). So each ply's
   list starts where the previous ply's ended.

So a move list is an array of 4-byte entries, `{move, info}`, from the
ply's base downwards, ending with `{0, 0}`. The search reads it from
the base down (`sub si,4; mov dx,[si]` at `0DAA`, `1264`, `150E`), and
the frame keeps the position (pattern 4).

**In C:**

```c
struct move_entry { uint16_t move, info; };
move_entry *p = list_base[ply];          /* 7076 + ply */
...
if (m != skip1 && m != skip2)
    *--p = (move_entry){ m, target };    /* push dx; push ax */
...
*--p = (move_entry){ 0, 0 };
list_base[ply + 1] = p;
```

The helpers become functions that take `p`, and the thread becomes the
loop of pattern 2. The lists stay where they are in memory, so this
needs no real stack and can be done on its own.

### 2. Threaded piece lists (evaluation, move generation)

**The piece lists.** Each side has a list of piece slots:
- white's at `6700`..`671E`, black's at `6780`..`679E`;
- each list is filled downwards from its king, which is added first
  (`3439`, with a check that each side has exactly one king);
- a slot at `bx` holds four words:

  | Word | Contents | From |
  |---|---|---|
  | `[bx]` | the piece's evaluation handler | `073E` table, word 0 |
  | `[bx+20]` | its move-generation handler | word 1 |
  | `[bx+40]` | its square | |
  | `[bx+60]` | a word of flags | word 2 |

  The table at `073E` has one 8-byte row per piece code AND `B8h`.
  Word 3 of the row is the base of the piece's value table, which
  set-up uses (`34F6`).

Set-up adds the pieces in a fixed order: the kings, then types `10`,
`08` and `18`. It then stores the list heads at `5A48` and `5A4A`
(`345E`), and adds types `20` and `28` after that, below the heads.

**Evaluation runs a list as threaded code.** `2974` pushes SI and a
zero and enters white's list at its head: `mov si,[5A48]; lodsw; jmp
ax`. Each handler deals with its piece, for example a slider scans its
rays (`2E2E`..`2F6F`). It then ends with `lodsw; jmp ax`, Forth's
`NEXT`, which goes to the next slot's handler. The handlers are:
- `2989`, a bare `NEXT`: for the piece types that have no evaluation of
  their own. Make also puts it into a captured piece's slot (`1C99`),
  so captured pieces are skipped rather than removed. The
  move-generation word gets `30DA`, which skips the slot the same way.
- the white king's `298C`: `mov si,[5A4A]; lodsw; jmp ax`, which goes
  on with black's list;
- the black king's `2A3B`, which finishes the evaluation.

In a running search, all 3,563 evaluations went through `298C`, `2A3B`
and `2B29`, and returned to the caller of `2974` with SP back where it
was. The three apparent exceptions were cases where the log missed a
return point.

Make and unmake keep the list heads up to date (`1D47`, `204A`), for
example when a promotion adds a slot. Move generation works the same
way, from the handlers in the `[bx+20]` words (`3146`..`3213`, and the
kings' `3320`/`3325`, which end the list).

This accounts for most of the hot routines that are not clean: `2974`,
`298C`, `2993`..`2A3B`, `2B1E`/`2B62`, `2E2E`..`2F7C`, `3146`..`3213`.

**In C:**

```c
for (slot = head[side]; ; slot++) {
    switch (slot->eval) {
    case SKIP:  break;                        /* 2989 */
    case KING_W: slot = head[BLACK] - 1; break; /* 298C */
    case KING_B: finish(); return;            /* 2A3B */
    case SLIDER_...: ...                      /* 2E2E.. */
    }
}
```

Here the handler addresses become an enum, set from the piece-type
table, and the threaded order (from the head up to the king) is kept,
because it decides the order of evaluation. The slot layout stays as
it is for now, because the rest of the code reads it by address.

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
8086 stack. Checked on a running search: an engine built with trace
hooks at the places below logged SP, the ply and the top of the stack.

1. **The move loop** (`150E`; `0DAA` at the root). It walks the ply's
   move list backwards
   (`sub si,4`). For each move it calls make, which leaves the move's
   undo block on the stack: 6 bytes for a quiet move, more for a
   capture. Then it calls the ply's routine through the table at
   `5A92` + ply (`call [di]` at `151E`, `0DC1`; `call ax` at `155B`).
2. **The per-ply routine returns** (it is an ordinary call), with its
   decision in the flags and a score in BP:

   | Result | What follows | Count in a small search |
   |---|---|---|
   | ZF set | unmake, next move (`14FB`) | 2709 |
   | ZF and SF clear | go down a ply (`12F4`) | 358 |
   | SF set | cutoff: unmake (`14C7`), then back up (`14DA`) | 244 |
3. **Going down a ply** (`12F4`..`1305`) pushes a frame of four words on
   top of the move's undo block, and sets the new ply (`131C`). No
   return address is involved. A second loop (`1264`..`1276`) makes a
   move and goes down without calling the per-ply routine: 144 of the
   502 descents in the log.
4. **Going back up**, when the move list is used up (`1470`: the ply
   goes down by 2, `147A`) or after a cutoff (`14DA`), pops the frame.
   Two words go to `5A6E`, then SI and `714C` are restored. Then it
   unmakes the parent's move (`1484`, `14E4`) and goes on with the
   parent's moves.
5. **The root.** The move loop at the root ply (ply counter 2) is a
   separate one (`1264`..`1276`, make at `126D`). It goes down a ply
   without calling a per-ply routine (144 of the 502 descents in the
   log). It also checks for a repetition (`41B5`) and, at the root
   only, the clock (`127B`..`12C3`).

So between the root and the current ply, the machine stack holds, top
first: the current ply's frame, the undo block of the move that led to
it, the parent's frame, the undo block of the parent's move, and so on.
Example from the log, at ply `0A` in the move loop (SP = 9432):

```
2101 A685 8FB8 0003   frame of ply 0A: 5A70, 5A6E, SI, 714C
5B2E 86EC 7FFF        undo block of ply 08's move: address, old
                      contents, flag (the sentinel 5A42 = 7FFF)
...                   frame of ply 08, and so on
```

**The iteration driver.** The game loop calls `0FFD` at `244A`. It:
1. generates the root moves (`3407`, `30B0`);
2. scores each of them one ply deep with the sub-search `0D92` (called
   through `0D8C`; `0D92` is also called from the move loop at `140E`);
3. looks for a book move (`4249`);
4. runs the iterations. Each one builds the per-ply table (`195B`),
   calls the iteration's search `1267` (`108A`, with SI pushed around
   it), and decides from the result, the level and the clock whether
   to go on (`108E`..`10C5`);
5. at the end (`10C7`), adds the search's time to the clock account
   `7268`, stores the result, and returns AX = 1 (`10E6`) or 0
   (`10EE`).

**Non-local exits.** Three paths leave the search other than by
backing up ply by ply:
1. **Time out at the root** (`12C5`..`12CB`). At the root ply, after
   the clock check, it unmakes the move and returns from `1267` to the
   driver. At that ply only the return address is left on the stack,
   so this is an ordinary return.
2. **Cutoff at the root** (`14CA`..`14D2`, then `1466` and `1147`).
   The cutoff path goes back up a ply. If that reaches ply 0, the root
   move has failed high, and it jumps into the driver:
   - `inc sp; inc sp` drops the return address of `call 1267`;
   - `pop si` takes the SI that the driver pushed;
   - it notes the new best move (`11A6`, `114C`..`1155`) and starts the
     iteration's search again (`1159`, `1089`).

   In C (`psion_engine/search.c`): `iteration_search()` returns
   `HAND_JUMP | 1147` with the failed move's entry, and the driver puts
   it first and searches again.
3. **Cutoff in the sub-search `0D92`.** It pushes SI and `03E0`, and on
   a cutoff (`0DC5`) unmakes, drops those two words and its own return
   address (`add sp,6` at `0D9C`), and goes on at the caller's cutoff
   path (`14CA`). In C: `subsearch()` returns `SUB_CUTOFF` with the
   move's entry, and its caller goes on at its cutoff path.

The other returns that `tools/stackfx.py` flags (`10E6`, `10EE`,
`1465`) are balanced. The analysis only loses track of the depth where
paths push SI differently (`1060`/`1067` and `1141`).

**The frame.** Going down a ply (`12F4`..`1305`) pushes four words:
1. `714C`, the remaining depth budget. Right after the push it is
   reduced by 1 or 2, depending on the move (`test dh,0A0h`, `1306`):
   an extension rule.
2. SI, the position in the parent's move list.
3. `5A6E` and `5A70`. The current move's list entry is then copied into
   them, and the adapter reads the move being searched from there.

**In C:** first (a), an explicit stack of ply records, which stays
iterative and keeps Lang's per-ply routine table:

```c
struct ply {
    uint16_t cur[2];      /* 5A6E, 5A70: the move being searched */
    move_entry *next;     /* SI: position in the parent's move list */
    uint16_t budget;      /* 714C: depth budget */
    undo_mark undo;       /* where the undo block of this ply's move starts */
};
```

Going down becomes `++ply` (save the four words), and going back up
becomes `--ply` (restore them) plus unmake to the mark. The per-ply
routine becomes a function that returns its decision
(`DONE`, `DEEPER`, `CUTOFF`) instead of flags. Later, perhaps (b), a
recursive search.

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

### 5. The end of the evaluation: a work list on the stack, and loops through DI

The black king's handler (`2A3B`) finishes the evaluation, using two
more devices.

**A work list on the stack.**
1. `2974` pushes SI and then a zero before it starts the thread.
2. Handlers in the thread can push items on top of that zero. The
   sliders' ray scans (`2E2E`..`2F7C`) push conditionally, which is why
   their stack depth differs by path.
3. At `2A27` the finishing code pops items (`pop cx; jcxz`) until it
   reaches the zero. Each item is handled through the table at `077E`
   (rows `0786`..`07A6`, `jmp [si]` at `2A22`), by `2993`, `29C4` or
   `29DF`.

In a running search, 3,430 of 3,565 evaluations had no item and 135 had
one (handled by `29C4` 81 times, `29DF` 52 times, `2993` twice).

**Loops continued through DI.** The finishing code then loops over each
side's list: from `5A44`, with DI = `2B29` (`2B19`); then from `5A46`,
with DI = `2B6D` (`2B5D`). The loop body ends its many branches with
`jmp di` (`2C1A`, `2C26`, `2C3D`, `2C48`), which is a `continue` whose
target depends on the side. The lifter makes `2B1E`, `2B4D` and `2B62`
entries only because they are reached this way. They are pieces of this
loop, not routines, so `tools/stackfx.py`'s "goes to the caller's
caller" for them, and "goes to #2B29" for `2A3B`, mean only that.

**The end.** At `2CCB`..`2CDD` it pops the two words that `2974`
pushed (the zero, and SI) and returns to `2974`'s caller. In the same
search, 3,564 of the 3,565 evaluations ended there with SP back at the
return address. The other one was probably the last, cut off when the
search stopped.

**In C:**
- the work list becomes a small array that the handlers append to and
  the finishing code empties in reverse order;
- the two DI loops become one loop over the two sides, with `continue`;
- the evaluation is one function, `evaluate()`, from `2974` to `2CDD`.

### 6. The game loop resets SP

`mov sp,947C` at `2420`, `26EB` and `2818` restarts the game loop with
an empty stack, like a `longjmp` (new game, take-back, abort). The
game loop in C (`psion_engine/game.c`) keeps it: it sets SP there (and empties
the C stacks, `psion_stack_reset()`) and goes on at the label.

### 7. Smaller cases

- **A callback in BP.** `3679`, `3F77` and `3FE5` share a helper that
  calls the routine whose address is in BP (`call bp` at `3FF5`). In C
  this is a function-pointer parameter.
- **The book lookup's own stack.** `4249` (called from the iteration
  driver at `1058`, and from the game loop at `2548`) walks the book tree
  at `095C` depth first. It pushes its position when it follows a move
  of the game (`push di`, `42CA`), and pops it when it backtracks
  (`pop di`, `4271`). BX counts the depth, and it pops only while BX is
  not negative. So the stack stays balanced, though the static analysis
  cannot see that and reports "pops its return address". In C this is
  a small array used as a stack.
- **The key handlers.** The game loop calls them through the key table
  (`call bx` at `25D2`). In C (`psion_engine/game.c`) the table is still read,
  and the handler's address chooses the function.

## All routines accounted for

Of the 207 routines, 95 are clean. The other 112 are covered as follows:

| Routines | Why not clean | Pattern |
|---|---|---|
| 17: `0D8C`..`1934` | the search, the iteration driver, the per-ply routines | 3, 4 |
| 2: `1C5C`, `1FB8` | make and unmake | 3 |
| 15: `2974`..`2B62`, `2E2E`..`2F7C` | evaluation | 2, 5 |
| 11: `30B0`..`3325` | move generation | 1, 2 |
| 49 | only host calls, stop points or trace hooks, or calls to routines that are not clean | none: their own code uses the stack plainly |
| 14: `0368`, `0861`, `0BCB`, `0CF3`, `267A`..`27F4`, `3407`, `3483` | the game loop and the key handlers, which share its code | 6, 7 |
| 3: `3679`, `3F77`, `3FE5` | the callback in BP | 7 |
| 1: `4249` | the book lookup | 7 |

## Order for phase 6b

- **Can be done alone:** the 95 clean routines; move generation
  (pattern 1); and the evaluation, `2974`..`2CDD` (patterns 2 and 5
  together, as one function). Each leaves the stack as it found it, so
  the make-by-make validation stays exact. This is true for the
  evaluation's work list too, as long as it stays on the machine stack.
  Moving it to an array changes memory only below SP, which the
  validation could be told to ignore.
- **Must change together:** patterns 3 and 4, make, unmake and the
  search's frames, because they share the machine stack. The
  validation must then leave out the stack's memory (around `947C`
  downwards) and compare the undo data and frames by their meaning.
  Before that, make and unmake can be rewritten alone if they keep
  Lang's stack layout exactly (the return address in `5A4C`, the
  6-byte records, the return through `[5A4C]`): then they leave memory
  as the lifted code does, and the check of each call still applies.
  The change of layout (an explicit undo stack and C frames) comes
  after, as one step.
- **Last, or never:** pattern 6.
