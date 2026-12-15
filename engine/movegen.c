/* Richard Lang's move generator (Psion Chess 2.13, 0259:30B0..33D8),
 * rewritten by hand from the lifted code (tools/lift.py).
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
 * addresses its helpers' calls leave in the list. (Checked call by call
 * against the lifted code until phase 8.)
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
    set_ml16(g->list, v);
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
    return move != g->skip1 && move != SCRATCH->skip;
}

/* A call from code that runs on the move list's stack: the return
 * address goes into the list, and the helper pops it again. */
static void call_on_list(struct gen *g, uint16_t ret)
{
    push(g, ret);
    (void)ml16(g->list);
    g->list += 2;
}

/* 312D: an en-passant capture by the pawn at bx. */
static void en_passant(struct gen *g, int s)
{
    uint16_t to = (uint8_t)(ENTRY(V_LAST_MOVE)->to + g->side);
    uint16_t move = (uint16_t)((((uint8_t)s) << 8 | to) + 1);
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
static void slider(struct gen *g, int black, int n, uint16_t dirs, uint8_t step)
{
    int s = SQUARE_OF(black, n);
    uint8_t fsq = (uint8_t)s;
    uint8_t dh = 0;
    for (;;) {
        for (int back = 0; back < 2; back++) {
            int d = back ? -step : step;
            dh = 0;
            for (;;) {
                s += d;
                dh = CELL(s).piece;
                if (dh != 0)
                    break;
                uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)s);
                if (move != g->skip1)
                    add(g, g->side, move);
            }
            if (!BORDER(dh)) {
                dh ^= g->side;
                if (!(dh & 0x80)) {
                    dh = 0;
                    uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)s) + 1);
                    if (wanted(g, move))
                        add(g, g->side, move);
                }
            }
            /* Back to the piece's square (Lang's sub bx,cx; mov bl,ah:
             * the square before the ray's end is on the board). */
            s = fsq;
        }
        step = (uint8_t)(step + data8(++dirs));
        if (step == 0)
            break;
    }
    g->dh = dh;
}

/* 31C8: a leaper. From the square 42h before it, the steps at 071E..
 * (ending in 0) lead to its targets in turn. */
static void leaper(struct gen *g, int black, int n)
{
    int s = SQUARE_OF(black, n);
    uint8_t fsq = (uint8_t)s;
    uint16_t dirs = 0x071D;
    s -= 0x42;
    uint8_t dh = CELL(s).piece;
    for (;;) {
        if (dh == 0) {
            uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)s);
            if (move != g->skip1)
                add(g, g->side, move);
        } else if (!BORDER(dh)) {
            dh ^= g->side;
            if (!(dh & 0x80)) {
                uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)s) + 1);
                if (wanted(g, move))
                    add(g, g->side, move);
            }
        }
        uint8_t d = data8(++dirs);
        if (d == 0)
            break;
        s += d;
        dh = CELL(s).piece;
    }
    g->dh = 0;
}

/* The pawn's captures (3236..3271): one square to each side of the
 * square ahead, bx. */
static void pawn_captures(struct gen *g, uint8_t fsq, int s)
{
    s += 2;
    for (int i = 0; i < 2; i++) {
        if (i == 1)
            s = (uint8_t)(s - 4);   /* within the board's page, as Lang's bl */
        uint8_t cl = CELL(s).piece;
        if (cl == 0 || BORDER(cl))
            continue;
        cl ^= g->side;
        if (cl & 0x80)
            continue;
        uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)s) + 1);
        if (wanted(g, move))
            add(g, cl, move);
    }
}

/* The capture-promotions of a pawn whose way ahead is blocked on the
 * seventh rank (32A2..32C5), through the helper at 32DC. */
static void pawn_capture_promotions(struct gen *g, uint8_t fsq, int s)
{
    static const uint16_t ret[2] = { 0x32B3, 0x32C5 };
    s += 2;
    for (int i = 0; i < 2; i++) {
        if (i == 1)
            s = (uint8_t)(s - 4);   /* within the board's page, as Lang's bl */
        uint8_t cl = CELL(s).piece;
        if (cl == 0 || BORDER(cl))
            continue;
        cl ^= g->side;
        if (cl & 0x80)
            continue;
        call_on_list(g, ret[i]);
        promotions(g, (uint16_t)((fsq << 8 | (uint8_t)s) + 1), cl);
    }
}

/* 3213: a pawn. dx is its step ahead (20h or -20h, from the side). On
 * the ranks where (from-square & C0h) has even parity, the second and
 * seventh, a pawn can make a double step or a promotion. */
static void pawn(struct gen *g, int black, int n)
{
    int s = SQUARE_OF(black, n);
    uint8_t fsq = (uint8_t)s;
    int dx = (int8_t)g->side;
    g->dh = (uint8_t)((uint16_t)dx >> 8);
    s += dx;
    uint8_t cl = CELL(s).piece;
    uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)s);

    if (!EVEN(fsq & 0xC0)) {
        /* An ordinary step; a promotion if the target is on the last
         * rank (even parity of its C0h bits). */
        if (cl == 0 && move != g->skip1)
            add(g, EVEN((uint8_t)s & 0xC0) ? 0x2000 : 0, move);
        pawn_captures(g, fsq, s);
        return;
    }
    if (cl == 0) {
        int s2 = s + dx;
        uint8_t cl2 = CELL(s2).piece;
        if (cl2 == 0) {
            /* The step, and the double step (from-square + 1). */
            if (move != g->skip1)
                add(g, 0, move);
            uint16_t dbl = (uint16_t)((uint8_t)(fsq + 1) << 8 | (uint8_t)s2);
            if (dbl != g->skip1)
                add(g, 0, dbl);
            pawn_captures(g, fsq, s);
        } else if (!BORDER(cl2)) {
            /* The square two ahead is taken: only the step. */
            if (move != g->skip1)
                add(g, cl2, move);
            pawn_captures(g, fsq, s);
        } else {
            /* The step reaches the last rank: the promotions, then the
             * capture-promotions. */
            promotions(g, move, cl2);
            pawn_capture_promotions(g, fsq, s);
        }
        return;
    }
    /* The square ahead is taken. */
    uint8_t beyond = CELL(s + dx).piece;
    if (beyond == 0 || !BORDER(beyond))
        pawn_captures(g, fsq, s);
    else
        pawn_capture_promotions(g, fsq, s);
}

/* 3320, 3325: the king, last in the list (3320 black's, 3325 white's).
 * Its steps to squares the opponent attacks are left out. Returns CX as
 * Lang's code leaves it. */
static uint16_t king(struct gen *g, int black, int n)
{
    int s = SQUARE_OF(black, n);
    int opp = !black;                   /* the opponent's attack table */
    uint16_t ax = (uint16_t)(((uint8_t)s) << 8);
    uint16_t cx = 0;

    /* Castling: the king has not moved (bit 2) and is not in check. */
    if (!(CELL(s).piece & 0x04) && !(STATE->last_flags & 0x80)) {
        uint8_t al = CELL(s + 2).piece | CELL(s + 4).piece;
        if (al == 0 && (al = CELL(s + 6).piece) != 0 && !(al & 0x04)
                && (cx = ATTACKS(opp, s + 2).word | ATTACKS(opp, s + 4).word) == 0) {
            ax = (uint16_t)(((ax & 0xFF00) | (uint8_t)s) + 0x104);
            if (ax != g->skip1)
                add(g, cx, ax);
            ax = (uint16_t)(ax - 0x100);
        }
        al = CELL(s - 2).piece | CELL(s - 4).piece | CELL(s - 6).piece;
        if (al == 0 && (al = CELL(s - 8).piece) != 0 && !(al & 0x04)
                && (cx = ATTACKS(opp, s - 2).word | ATTACKS(opp, s - 4).word) == 0) {
            ax = (uint16_t)(((ax & 0xFF00) | (uint8_t)s) + 0xFC);
            if (ax != g->skip1)
                add(g, cx, ax);
            ax = (uint16_t)(ax - 0x100);
        }
    }

    /* The king's steps: from the square 22h before it, the steps at
     * 0726.. (ending in 0). A target the opponent attacks is left out. */
    uint16_t dirs = 0x0725;
    s -= 0x22;
    cx = 0;
    for (;;) {
        s += cx;
        cx = CELL(s).piece;
        if (cx == 0) {
            cx = ATTACKS(opp, s).word;
            if (cx == 0) {
                ax = (uint16_t)((ax & 0xFF00) | (uint8_t)s);
                if (ax != g->skip1)
                    add(g, cx, ax);
            } else {
                cx = 0;
            }
        } else if (!BORDER(cx)) {
            cx = (uint8_t)(cx ^ g->side);
            if (!(cx & 0x80)) {
                cx = ATTACKS(opp, s).word;
                if (cx == 0) {
                    ax = (uint16_t)(((ax & 0xFF00) | (uint8_t)s) + 1);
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
    g->bx = (uint16_t)(BOARD_AT + s);
    return cx;
}

/* What Lang's registers are left with (for the callers that read them). */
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
    SCRATCH->skip = skip2;

    /* The ply's base, and SP pointed at it (the old SP, after a push of
     * where the next ply's base goes, kept at 6FE). */
    uint16_t base = LIST_BASE(PLY2);
    uint16_t slot = (uint16_t)(LIST_BASES_AT + PLY2 + 2);    /* the next's */
    /* (Lang's SP has the return address on top; ours does not.) */
    uint16_t sp = (uint16_t)(stack - 4);
    WW(sp, slot);
    SCRATCH->gen_sp = sp;
    g.list = base;

    /* The side to move (bit 7 of 5A72: black), and its piece list. */
    int black = (STATE->side & 0x80) != 0;
    uint16_t dx = black ? 0x0020 : 0xFFE0;
    /* The first slot in use (5A44, 5A46: the address of its square's
     * word). */
    int n = ((black ? POSV->first[1] : POSV->first[0]) - 0x40 - (black ? 0x6780 : 0x6700)) / 2;
    g.side = (uint8_t)dx;
    g.dh = (uint8_t)(dx >> 8);

    /* En passant, if the last move was a double step (bit 0 of 5A6F)
     * and exactly one of bits 6 and 7 of its target is set: the pawns to
     * each side of its target. */
    if (ENTRY(V_LAST_MOVE)->from & 1) {
        uint8_t last = ENTRY(V_LAST_MOVE)->to;
        if (!EVEN(last & 0xC0)) {
            int s = (uint8_t)(0x02 + last);
            static const uint16_t ret[2] = { 0x3110, 0x312A };
            for (int i = 0; i < 2; i++) {
                if (i == 1)
                    s = (uint8_t)(s - 4);   /* within the board's page */
                uint8_t p = CELL(s).piece;
                if (p == 0 || BORDER(p) || !((p ^ g.side) & 0x80)
                        || (p & 0x28) != 0x28)
                    continue;
                call_on_list(&g, ret[i]);
                en_passant(&g, s);
            }
        }
    }

    /* The pieces, in the order of the piece list. */
    uint16_t cx;
    for (;; n++) {
        if (n == 16) {
            /* The side's king has been captured (see engine/evaluate.c):
             * its handler, which ends the list, is gone, and Lang's walk
             * runs past the table (into the squares' words). The list
             * ends here, without king moves. */
            psion_notice("a king was captured in the search (Psion 2.13 allows "
                         "a king next to the other king); scored as lost for its side");
            cx = 0;
            break;
        }
        uint16_t handler = PIECES(black)->gen[n];
        switch (handler) {
        case 0x30DA:            /* an empty slot (a captured piece) */
            continue;
        case 0x3146:
            slider(&g, black, n, 0x0719, 0x1E);
            continue;
        case 0x314B:
            slider(&g, black, n, 0x071B, 0x20);
            continue;
        case 0x3153:
            slider(&g, black, n, 0x0717, 0x1E);
            continue;
        case 0x31C8:
            leaper(&g, black, n);
            continue;
        case 0x3213:
            pawn(&g, black, n);
            continue;
        case 0x3320:
        case 0x3325:
            if ((handler == 0x3320) != black)
                psion_fault(handler, "move generator: the other side's king");
            cx = king(&g, black, n);
            break;
        default:
            psion_fault(handler, "move generator: unknown handler");
            continue;
        }
        break;
    }

    /* The end of the list, and where the next ply's list starts. */
    push(&g, cx);
    push(&g, cx);
    uint16_t end = g.list;
    sp = SCRATCH->gen_sp;
    uint16_t di = RW(sp);
    sp = (uint16_t)(sp + 2);
    int next = di - LIST_BASES_AT;      /* the next ply's base */
    LIST_BASE(next) = end;
    di = (uint16_t)(di + 2);
    uint16_t si = LIST_BASE(next - 2);
    set_ml16(si + 2, cx);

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
