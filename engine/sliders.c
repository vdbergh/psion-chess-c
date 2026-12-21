/* Richard Lang's evaluation of the sliding pieces (Psion Chess 2.13,
 * 0259:2E2E..2F6E for white, 2F6F..30AF for black), rewritten by hand
 * from the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * These are handlers of the evaluation's threaded code (docs/porting/stack.md,
 * patterns 2 and 5): each is entered with SI just past its slot in the
 * piece list, and ends by jumping to the next slot's handler
 * (lodsw; jmp ax). Each scans the piece's lines:
 *
 * - the bishop (2E2E, 2F6F): the diagonals, steps 22h and 1Eh;
 * - the rook (2E3B, 2F7C): the rank (step 2), then the file (20h);
 * - the queen (2E36, 2F77): the rank, the file, then the diagonals.
 *
 * Along each half-line it:
 * - counts the empty squares in BP (the evaluation's score: up for
 *   white, down for black);
 * - adds DH (1 for a bishop, 10h for a rook, 4 for a queen) to the
 *   attack table of the side, at the first piece it meets ([bx+180h]
 *   for white, [bx+190h] for black), and at the pieces behind it
 *   ([bx+181h], [bx+191h]) as long as they are of a type in DL
 *   (x-rays);
 * - behind an enemy piece, looks for a second enemy piece that the
 *   first is pinned to or skewers. If it finds one, it gives a bonus of
 *   2 (in BP and in the word at 700) and adds an item (the first piece's
 *   square and the step) to the work list for the end of the evaluation
 *   (Lang pushed it on the stack).
 *
 * Along the rank, the rook and the queen count the empty squares in a
 * temporary BP: their real BP is kept at 700 (with the bonuses) and
 * comes back for the file.
 *
 * Only the evaluation (engine/evaluate.c) calls these.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* PF after an operation with this 8-bit result: set if even parity. The
 * board's border squares have even parity, pieces odd. */
#define EVEN(x) (psion_parity[(uint8_t)(x)])

struct scan {
    struct eval *e;
    int black;          /* which side's piece */
    uint8_t king;       /* the enemy king's square */
    uint16_t ax, cx, bp;
    int sq;             /* BX: the square reached */
    uint8_t dl, dh;
    int di;             /* the piece's square */
};

/* A piece of the scanning side: bit 7 clear for white, set for black. */
static int own(const struct scan *s, uint8_t piece)
{
    return s->black ? (piece & 0x80) != 0 : (piece & 0x80) == 0;
}

static void count(struct scan *s)
{
    s->bp = (uint16_t)(s->black ? s->bp - 1 : s->bp + 1);
}

static void add_attack(struct psion_position *pos, struct scan *s, int xray)
{
    struct ray *r = &RAYS(pos, s->black, s->sq);
    if (xray)
        r->xray = (uint8_t)(r->xray + s->dh);
    else
        r->first = (uint8_t)(r->first + s->dh);
}

/* The square after bx in direction d that is not empty; counts the empty
 * ones if `counting`. Returns its contents (AL). */
static uint8_t next_piece(struct psion_position *pos, struct scan *s, int d, int counting)
{
    uint8_t al;
    for (;;) {
        s->sq += d;
        al = CELL(pos, s->sq).piece;
        if (al != 0)
            return al;
        if (counting)
            count(s);
    }
}

/* One half-line from the piece's square, in direction d. */
static void half_line(struct psion_position *pos, struct scan *s, int d)
{
    uint8_t al, ah;
    s->ax = 0;
    s->sq = s->di + d;
    al = CELL(pos, s->sq).piece;
    if (al == 0) {
        count(s);
        al = next_piece(pos, s, d, 1);
    }
    if (EVEN(al))
        return;                         /* the border */
    add_attack(pos, s, 0);
    if (own(s, al))
        goto xray;

    /* An enemy piece. */
    ah = (uint8_t)s->sq;
    s->ax = (uint16_t)(ah << 8 | al);
    al &= s->dl;
    if (al != 0) {
        /* X-ray through it (2EA2). */
        al = 0;
        count(s);
        al = next_piece(pos, s, d, 1);
        s->ax = (uint16_t)(ah << 8 | al);
        if (EVEN(al))
            return;
        if (own(s, al)) {
            add_attack(pos, s, 1);
            goto xray;
        }
        add_attack(pos, s, 1);
        if (al & s->dl)
            goto xray_on;
        if (!(al & 1))
            return;
        goto item;
    }
    /* What is behind it (2E80). */
    al = next_piece(pos, s, d, 0);
    s->ax = (uint16_t)(ah << 8 | al);
    if (EVEN(al) || own(s, al))
        return;
    if (ah == s->king) {
        /* The first piece is the king: a skewer. */
        add_attack(pos, s, 0);
        goto bonus;
    }
    /* ror al,1 twice: bits 0 and 1 of the piece behind. */
    if (!(al & 1))
        return;
    if ((al & 2) && s->dh == 0x04)
        goto bonus;
item:
    /* An item for the end of the evaluation: the first piece's square
     * and the step. */
    s->ax = (uint16_t)(ah << 8 | (uint8_t)s->cx);
    if (s->e->nitems >= EVAL_ITEMS)
        psion_fault(0x2EC7, "evaluation: too many pins");
    s->e->items[s->e->nitems++] = s->ax;
bonus:
    s->bp = (uint16_t)(s->black ? s->bp - 2 : s->bp + 2);
    SCRATCH(pos)->slider = (uint16_t)(SCRATCH(pos)->slider + (s->black ? -2 : 2));
    return;

xray:
    /* Own piece (2E61): go on through it if it is of a type in DL. */
    while (al & s->dl) {
xray_on:
        s->ax = 0;
        count(s);
        al = next_piece(pos, s, d, 1);
        s->ax = al;
        if (EVEN(al))
            return;
        add_attack(pos, s, 1);
    }
}

/* The common part: the lines in turn, as the step in CX, the types to
 * x-ray through in DL and the attack weight in DH say. */
static void scan(struct psion_position *pos, struct eval *e, int n, int black, uint16_t dx, uint16_t cx,
                 int save_bp, uint16_t handler)
{
    struct scan s;
    s.e = e;
    s.black = black;
    s.king = (uint8_t)SQUARE_OF(pos, !black, 15);
    s.ax = handler;             /* Lang's AX: the handler's address */
    s.sq = 0;
    s.bp = e->score;
    s.dl = (uint8_t)dx;
    s.dh = (uint8_t)(dx >> 8);
    s.cx = cx;
    if (save_bp) {
        /* xchg bp,ax: along the rank, BP counts from the handler's
         * address (the count is dropped); the real BP is kept at 700. */
        uint16_t t = s.bp;
        s.bp = s.ax;
        s.ax = t;
        SCRATCH(pos)->slider = s.ax;
    }
    s.di = SQUARE_OF(pos, black, n);

    for (;;) {
        half_line(pos, &s, (int16_t)s.cx);
        half_line(pos, &s, -(int16_t)s.cx);
        uint8_t cl = (uint8_t)(s.cx - 4);
        s.cx = (uint16_t)((s.cx & 0xFF00) | cl);
        if (EVEN(cl))
            continue;           /* the second diagonal (1Eh) */
        if (!(cl & 0x80))
            break;              /* done */
        s.cx = (uint16_t)(s.cx - 1);
        if (!EVEN(s.cx)) {
            /* After the rank: the file, with the real BP back. */
            s.cx = 0xFFE0;
            uint16_t t = SCRATCH(pos)->slider;
            s.ax = s.bp;
            s.bp = t;
            continue;
        }
        /* After the file: the queen goes on with the diagonals. */
        if (s.dh == 0x10)
            break;              /* the rook: done */
        s.dl = 0x10;
        s.cx = 0x22;
    }
    e->score = s.bp;
}

void scan_slider(struct psion_position *pos, struct eval *e, int n, int black, enum slider kind)
{
    switch (kind) {
    case BISHOP:
        scan(pos, e, n, black, 0x0110, 0x22, 0, black ? 0x2F6F : 0x2E2E);
        break;
    case QUEEN:
        scan(pos, e, n, black, 0x0402, 0x02, 1, black ? 0x2F77 : 0x2E36);
        break;
    case ROOK:
        scan(pos, e, n, black, 0x1002, 0x02, 1, black ? 0x2F7C : 0x2E3B);
        break;
    }
}
