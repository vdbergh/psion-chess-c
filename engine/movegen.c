/* Richard Lang's move generator (Psion Chess 2.13, 0259:30B0..33D8),
 * rewritten by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * It fills the current ply's move list with the moves of the side to
 * move, as described in docs/stack.md (pattern 1):
 *
 * - The list is an array of 4-byte entries {move, info} in the data
 *   segment. It is filled downwards from the ply's base (the word at
 *   7076 + ply) and ends with {0, 0}. Where it ends becomes the next
 *   ply's base. Lang's code points SP at the list and pushes the
 *   entries. Here `list` plays the role of SP, and writes the same words
 *   to the same places.
 * - A move is from-square << 8 | to-square (the low bytes of the
 *   squares' addresses on the board at 5B00). The to-square is odd for a
 *   capture. The from-square is changed for special moves (a double step
 *   and castling: + 1; promotions: + 0, 1, 10h, 11h).
 * - The pieces are visited in the order of the side's piece list, by
 *   the handler in each slot's move-generation word (pattern 2). The
 *   king's handler comes last and ends the list (or, if the king has
 *   been captured in the search, the end of the table).
 * - Two moves can be left out: BP and the word at 6FC (the entry at
 *   30B4, for the moves the search has already tried).
 *
 * The memory reads and writes, and the registers at the end, are those
 * of Lang's code, including what it leaves in BX and DH and the return
 * addresses its helpers' calls leave in the list. Built with
 * -DPSION_CHECK_HANDWRITTEN, every call runs both versions and compares
 * them (see tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

/* PF after an operation with this 8-bit result: set if even parity. */
#define EVEN(x) (psion_parity[(uint8_t)(x)])

/* The board's border squares have even parity, pieces odd; bit 7 is the
 * colour. */
#define BORDER(x) EVEN(x)

struct gen {
    uint16_t list;      /* SP in Lang's code: the end of the move list */
    uint16_t skip1;     /* BP: a move to leave out */
    uint8_t side;       /* DL: 20h when black is to move, E0h for white */
    uint8_t dh;         /* DH as Lang's code leaves it */
    uint16_t bx;        /* BX as the king's handler leaves it */
};

static void push(struct gen *g, uint16_t v)
{
    g->list -= 2;
    WW(g->list, v);
}

static void add(struct gen *g, uint16_t info, uint16_t move)
{
    push(g, info);
    push(g, move);
}

/* A capture is generated unless it is one of the moves to leave out. A
 * quiet move is checked only against the first (as in Lang's code). */
static int wanted(struct gen *g, uint16_t move)
{
    return move != g->skip1 && move != RW(0x06FC);
}

/* A call from code that runs on the move list's stack: the return
 * address goes into the list, and the helper pops it again. */
static void call_on_list(struct gen *g, uint16_t ret)
{
    push(g, ret);
    (void)RW(g->list);
    g->list += 2;
}

/* 312D: an en-passant capture by the pawn at bx. */
static void en_passant(struct gen *g, uint16_t bx)
{
    uint16_t to = (uint8_t)(RB(0x5A6E) + g->side);
    uint16_t move = (uint16_t)((((uint8_t)bx) << 8 | to) + 1);
    if (wanted(g, move))
        add(g, 0, move);
}

/* 32E0: the four promotions of a pawn's move (from-square + 0, 1, 10h,
 * 11h), the first with 20h in the high byte of its info word. */
static void promotions(struct gen *g, uint16_t move, uint8_t cl)
{
    static const uint8_t step[4] = { 0x00, 0x01, 0x0F, 0x01 };
    uint16_t info = 0x2000 | cl;
    for (int i = 0; i < 4; i++) {
        move = (uint16_t)((uint8_t)((move >> 8) + step[i]) << 8 | (uint8_t)move);
        if (wanted(g, move))
            add(g, info, move);
        info = 0;
    }
}

/* 3146, 314B, 3153: a sliding piece. dirs points at its direction steps
 * (0717..071B), first the step itself, then the differences to the next
 * one, ending in 0. Each step is used in both directions. */
static void slider(struct gen *g, uint16_t slot, uint16_t dirs, uint8_t step)
{
    uint16_t bx = RW(slot + 0x1E);
    uint8_t fsq = (uint8_t)bx;
    uint8_t dh = 0;
    for (;;) {
        for (int back = 0; back < 2; back++) {
            uint16_t d = back ? (uint16_t)-step : step;
            dh = 0;
            for (;;) {
                bx = (uint16_t)(bx + d);
                dh = RB(bx);
                if (dh != 0)
                    break;
                uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)bx);
                if (move != g->skip1)
                    add(g, g->side, move);
            }
            if (!BORDER(dh)) {
                dh ^= g->side;
                if (!(dh & 0x80)) {
                    dh = 0;
                    uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)bx) + 1);
                    if (wanted(g, move))
                        add(g, g->side, move);
                }
            }
            /* Back to the piece's square, keeping the high byte of the
             * square before the ray's end (sub bx,cx; mov bl,ah). */
            bx = (uint16_t)(((uint16_t)(bx - d) & 0xFF00) | fsq);
        }
        step = (uint8_t)(step + data8(++dirs));
        if (step == 0)
            break;
    }
    g->dh = dh;
}

/* 31C8: a leaper. From the square 42h before it, the steps at 071E..
 * (ending in 0) lead to its targets in turn. */
static void leaper(struct gen *g, uint16_t slot)
{
    uint16_t bx = RW(slot + 0x1E);
    uint8_t fsq = (uint8_t)bx;
    uint16_t dirs = 0x071D;
    bx = (uint16_t)(bx - 0x42);
    uint8_t dh = RB(bx);
    for (;;) {
        if (dh == 0) {
            uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)bx);
            if (move != g->skip1)
                add(g, g->side, move);
        } else if (!BORDER(dh)) {
            dh ^= g->side;
            if (!(dh & 0x80)) {
                uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)bx) + 1);
                if (wanted(g, move))
                    add(g, g->side, move);
            }
        }
        uint8_t d = data8(++dirs);
        if (d == 0)
            break;
        bx = (uint16_t)(bx + d);
        dh = RB(bx);
    }
    g->dh = 0;
}

/* The pawn's captures (3236..3271): one square to each side of the
 * square ahead, bx. */
static void pawn_captures(struct gen *g, uint8_t fsq, uint16_t bx)
{
    bx = (uint16_t)(bx + 2);
    for (int i = 0; i < 2; i++) {
        if (i == 1)
            bx = (uint16_t)((bx & 0xFF00) | (uint8_t)(bx - 4));
        uint8_t cl = RB(bx);
        if (cl == 0 || BORDER(cl))
            continue;
        cl ^= g->side;
        if (cl & 0x80)
            continue;
        uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)bx) + 1);
        if (wanted(g, move))
            add(g, cl, move);
    }
}

/* The capture-promotions of a pawn whose way ahead is blocked on the
 * seventh rank (32A2..32C5), through the helper at 32DC. */
static void pawn_capture_promotions(struct gen *g, uint8_t fsq, uint16_t bx)
{
    static const uint16_t ret[2] = { 0x32B3, 0x32C5 };
    bx = (uint16_t)(bx + 2);
    for (int i = 0; i < 2; i++) {
        if (i == 1)
            bx = (uint16_t)((bx & 0xFF00) | (uint8_t)(bx - 4));
        uint8_t cl = RB(bx);
        if (cl == 0 || BORDER(cl))
            continue;
        cl ^= g->side;
        if (cl & 0x80)
            continue;
        call_on_list(g, ret[i]);
        promotions(g, (uint16_t)((fsq << 8 | (uint8_t)bx) + 1), cl);
    }
}

/* 3213: a pawn. dx is its step ahead (20h or -20h, from the side). On
 * the ranks where (from-square & C0h) has even parity, the second and
 * seventh, a pawn can make a double step or a promotion. */
static void pawn(struct gen *g, uint16_t slot)
{
    uint16_t bx = RW(slot + 0x1E);
    uint8_t fsq = (uint8_t)bx;
    uint16_t dx = (uint16_t)(int16_t)(int8_t)g->side;
    g->dh = (uint8_t)(dx >> 8);
    bx = (uint16_t)(bx + dx);
    uint8_t cl = RB(bx);
    uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)bx);

    if (!EVEN(fsq & 0xC0)) {
        /* An ordinary step; a promotion if the target is on the last
         * rank (even parity of its C0h bits). */
        if (cl == 0 && move != g->skip1)
            add(g, EVEN((uint8_t)bx & 0xC0) ? 0x2000 : 0, move);
        pawn_captures(g, fsq, bx);
        return;
    }
    if (cl == 0) {
        uint16_t bx2 = (uint16_t)(bx + dx);
        uint8_t cl2 = RB(bx2);
        if (cl2 == 0) {
            /* The step, and the double step (from-square + 1). */
            if (move != g->skip1)
                add(g, 0, move);
            uint16_t dbl = (uint16_t)((uint8_t)(fsq + 1) << 8 | (uint8_t)bx2);
            if (dbl != g->skip1)
                add(g, 0, dbl);
            pawn_captures(g, fsq, bx);
        } else if (!BORDER(cl2)) {
            /* The square two ahead is taken: only the step. */
            if (move != g->skip1)
                add(g, cl2, move);
            pawn_captures(g, fsq, bx);
        } else {
            /* The step reaches the last rank: the promotions, then the
             * capture-promotions. */
            promotions(g, move, cl2);
            pawn_capture_promotions(g, fsq, bx);
        }
        return;
    }
    /* The square ahead is taken. */
    uint8_t beyond = RB(bx + dx);
    if (beyond == 0 || !BORDER(beyond))
        pawn_captures(g, fsq, bx);
    else
        pawn_capture_promotions(g, fsq, bx);
}

/* 3320, 3325: the king, last in the list. attacks is the offset of the
 * opponent's attack table from the board (300h for black, 480h for
 * white). Returns CX as Lang's code leaves it. */
static uint16_t king(struct gen *g, uint16_t slot, uint16_t attacks)
{
    uint16_t bx = RW(slot + 0x1E);
    uint16_t ax = (uint16_t)(((uint8_t)bx) << 8);
    uint16_t cx = 0;

    /* Castling: the king has not moved (bit 2) and is not in check. */
    if (!(RB(bx) & 0x04) && !(STATE->last_flags & 0x80)) {
        uint8_t al = RB(bx + 2) | RB(bx + 4);
        if (al == 0 && (al = RB(bx + 6)) != 0 && !(al & 0x04)
                && (cx = RW(bx + attacks + 2) | RW(bx + attacks + 4)) == 0) {
            ax = (uint16_t)(((ax & 0xFF00) | (uint8_t)bx) + 0x104);
            if (ax != g->skip1)
                add(g, cx, ax);
            ax = (uint16_t)(ax - 0x100);
        }
        al = RB(bx - 2) | RB(bx - 4) | RB(bx - 6);
        if (al == 0 && (al = RB(bx - 8)) != 0 && !(al & 0x04)
                && (cx = RW(bx + attacks - 2) | RW(bx + attacks - 4)) == 0) {
            ax = (uint16_t)(((ax & 0xFF00) | (uint8_t)bx) + 0xFC);
            if (ax != g->skip1)
                add(g, cx, ax);
            ax = (uint16_t)(ax - 0x100);
        }
    }

    /* The king's steps: from the square 22h before it, the steps at
     * 0726.. (ending in 0). A target the opponent attacks is left out. */
    uint16_t dirs = 0x0725;
    bx = (uint16_t)(bx - 0x22);
    cx = 0;
    for (;;) {
        bx = (uint16_t)(bx + cx);
        cx = RB(bx);
        if (cx == 0) {
            cx = RW(bx + attacks);
            if (cx == 0) {
                ax = (uint16_t)((ax & 0xFF00) | (uint8_t)bx);
                if (ax != g->skip1)
                    add(g, cx, ax);
            } else {
                cx = 0;
            }
        } else if (!BORDER(cx)) {
            cx = (uint8_t)(cx ^ g->side);
            if (!(cx & 0x80)) {
                cx = RW(bx + attacks);
                if (cx == 0) {
                    ax = (uint16_t)(((ax & 0xFF00) | (uint8_t)bx) + 1);
                    if (wanted(g, ax))
                        add(g, cx, ax);
                }
                cx = 0;
            }
        }
        cx = (uint16_t)((cx & 0xFF00) | data8(++dirs));
        if ((uint8_t)cx == 0)
            break;
    }
    g->bx = bx;
    return cx;
}

/* What Lang's registers are left with (for the lifted callers). */
struct gen_left {
    uint16_t ax, bx, cx, dx, di;
};

/* 30B4: generate the moves, leaving out skip1 and skip2 (Lang's BP and
 * AX; skip2 kept at 6FC), Lang's SP at `stack`. Returns the top of the
 * list (SI). */
static uint16_t generate(uint16_t skip1, uint16_t skip2, uint16_t stack, struct gen_left *l)
{
    struct gen g;
    g.skip1 = skip1;
    WW(0x06FC, skip2);

    /* The ply's base, and SP pointed at it (the old SP, after a push of
     * where the next ply's base goes, kept at 6FE). */
    uint16_t slot = (uint16_t)(0x7076 + PLY2);
    uint16_t base = RW(slot);
    slot = (uint16_t)(slot + 2);
    /* (Lang's SP has the return address on top; ours does not.) */
    uint16_t sp = (uint16_t)(stack - 4);
    WW(sp, slot);
    WW(0x06FE, sp);
    g.list = base;

    /* The side to move (bit 7 of 5A72: black), and its piece list. */
    uint16_t dx, si;
    if (STATE->side & 0x80) {
        dx = 0x0020;
        si = (uint16_t)(RW(0x5A46) - 0x20);
    } else {
        dx = 0xFFE0;
        si = (uint16_t)(RW(0x5A44) - 0x20);
    }
    g.side = (uint8_t)dx;
    g.dh = (uint8_t)(dx >> 8);

    /* En passant, if the last move was a double step (bit 0 of 5A6F)
     * and exactly one of bits 6 and 7 of its target is set: the pawns to
     * each side of its target. */
    if (RB(0x5A6F) & 1) {
        uint8_t last = RB(0x5A6E);
        if (!EVEN(last & 0xC0)) {
            uint16_t bx = (uint16_t)(0x5B00 | (uint8_t)(0x02 + last));
            static const uint16_t ret[2] = { 0x3110, 0x312A };
            for (int i = 0; i < 2; i++) {
                if (i == 1)
                    bx = (uint16_t)((bx & 0xFF00) | (uint8_t)(bx - 4));
                uint8_t p = RB(bx);
                if (p == 0 || BORDER(p) || !((p ^ g.side) & 0x80)
                        || (p & 0x28) != 0x28)
                    continue;
                call_on_list(&g, ret[i]);
                en_passant(&g, bx);
            }
        }
    }

    /* The pieces, in the order of the piece list. */
    uint16_t cx;
    for (;;) {
        uint16_t handler = RW(si);
        si = (uint16_t)(si + 2);
        switch (handler) {
        case 0x30DA:            /* an empty slot (a captured piece) */
            continue;
        case 0x3146:
            slider(&g, si, 0x0719, 0x1E);
            continue;
        case 0x314B:
            slider(&g, si, 0x071B, 0x20);
            continue;
        case 0x3153:
            slider(&g, si, 0x0717, 0x1E);
            continue;
        case 0x31C8:
            leaper(&g, si);
            continue;
        case 0x3213:
            pawn(&g, si);
            continue;
        case 0x3320:
            cx = king(&g, si, 0x0300);
            break;
        case 0x3325:
            cx = king(&g, si, 0x0480);
            break;
        default:
            if ((uint16_t)(si - 2 - 0x6740) < 0x20 || (uint16_t)(si - 2 - 0x67C0) < 0x20) {
                /* The side's king has been captured (see
                 * engine/evaluate.c): its handler, which ends the list,
                 * is gone, and the walk has run past the table. The
                 * list ends here, without king moves. */
                psion_notice("a king was captured in the search (Psion 2.13 allows "
                             "a king next to the other king); scored as lost for its side");
                cx = 0;
                break;
            }
            psion_fault(handler, "move generator: unknown handler");
            continue;
        }
        break;
    }

    /* The end of the list, and where the next ply's list starts. */
    push(&g, cx);
    push(&g, cx);
    uint16_t end = g.list;
    sp = RW(0x06FE);
    uint16_t di = RW(sp);
    sp = (uint16_t)(sp + 2);
    WW(di, end);
    di = (uint16_t)(di + 2);
    si = RW(di - 4);
    WW(si + 2, cx);

    if ((uint16_t)(sp + 2) != stack)
        psion_fault(0x30B4, "move generator: the stack not back");
    l->ax = end;
    l->bx = g.bx;
    l->cx = cx;
    l->dx = (uint16_t)(g.dh << 8 | g.side);
    l->di = di;
    return si;
}

uint16_t gen_moves_except(uint16_t skip1, uint16_t skip2, uint16_t stack)
{
    struct gen_left l;
    return generate(skip1, skip2, stack, &l);
}

/* 30B4 with Lang's registers */
uint32_t psion_gen_moves_except(struct psion_regs *r)
{
    if (r->df)
        psion_fault(0x30B4, "move generator with the direction flag set");
    struct gen_left l;
    r->si = generate(r->bp, r->ax, r->sp, &l);
    r->ax = l.ax;
    r->bx = l.bx;
    r->cx = l.cx;
    r->dx = l.dx;
    r->di = l.di;
    /* The flags of the king's last "or cl,cl". */
    r->cf = 0;
    r->zf = (uint8_t)l.cx == 0;
    r->sf = ((uint8_t)l.cx) >> 7;
    r->pf = EVEN(l.cx);
    return HAND_RET;
}

/* 30B0: generate all the moves. */
uint32_t psion_gen_moves(struct psion_regs *r)
{
    r->ax = 0;
    r->bp = 0;
    return psion_gen_moves_except(r);
}
