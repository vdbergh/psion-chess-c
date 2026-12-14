/* Richard Lang's evaluation of the sliding pieces (Psion Chess 2.13,
 * 0259:2E2E..2F6E for white, 2F6F..30AF for black), rewritten by hand
 * from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * These are handlers of the evaluation's threaded code (docs/stack.md,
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
 * Only the evaluation (engine/evaluate.c) calls these; it is checked at
 * each call of 2974.
 */
#include "psion_engine.h"
#include "handwritten.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

/* PF after an operation with this 8-bit result: set if even parity. The
 * board's border squares have even parity, pieces odd. */
#define EVEN(x) (psion_parity[(uint8_t)(x)])

struct scan {
    struct eval *e;
    int black;          /* which side's piece */
    uint16_t table;     /* its attack table: 180h (white), 190h (black) */
    uint16_t king;      /* the word holding the enemy king's square */
    uint16_t ax, bx, cx, bp;
    uint8_t dl, dh;
    uint16_t di;        /* the piece's square */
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

static void add_attack(struct scan *s, uint16_t offset)
{
    uint16_t a = (uint16_t)(s->bx + s->table + offset);
    WB(a, RB(a) + s->dh);
}

/* The square after bx in direction d that is not empty; counts the empty
 * ones if `counting`. Returns its contents (AL). */
static uint8_t next_piece(struct scan *s, uint16_t d, int counting)
{
    uint8_t al;
    for (;;) {
        s->bx = (uint16_t)(s->bx + d);
        al = RB(s->bx);
        if (al != 0)
            return al;
        if (counting)
            count(s);
    }
}

/* One half-line from the piece's square, in direction d. */
static void half_line(struct scan *s, uint16_t d)
{
    uint8_t al, ah;
    s->ax = 0;
    s->bx = s->di;
    s->bx = (uint16_t)(s->bx + d);
    al = RB(s->bx);
    if (al == 0) {
        count(s);
        al = next_piece(s, d, 1);
    }
    if (EVEN(al))
        return;                         /* the border */
    add_attack(s, 0);
    if (own(s, al))
        goto xray;

    /* An enemy piece. */
    ah = (uint8_t)s->bx;
    s->ax = (uint16_t)(ah << 8 | al);
    al &= s->dl;
    if (al != 0) {
        /* X-ray through it (2EA2). */
        al = 0;
        count(s);
        al = next_piece(s, d, 1);
        s->ax = (uint16_t)(ah << 8 | al);
        if (EVEN(al))
            return;
        if (own(s, al)) {
            add_attack(s, 1);
            goto xray;
        }
        add_attack(s, 1);
        if (al & s->dl)
            goto xray_on;
        if (!(al & 1))
            return;
        goto item;
    }
    /* What is behind it (2E80). */
    al = next_piece(s, d, 0);
    s->ax = (uint16_t)(ah << 8 | al);
    if (EVEN(al) || own(s, al))
        return;
    if (ah == RB(s->king)) {
        /* The first piece is the king: a skewer. */
        add_attack(s, 0);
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
    WW(0x0700, RW(0x0700) + (s->black ? -2 : 2));
    return;

xray:
    /* Own piece (2E61): go on through it if it is of a type in DL. */
    while (al & s->dl) {
xray_on:
        s->ax = 0;
        count(s);
        al = next_piece(s, d, 1);
        s->ax = al;
        if (EVEN(al))
            return;
        add_attack(s, 1);
    }
}

/* The common part: the lines in turn, as the step in CX, the types to
 * x-ray through in DL and the attack weight in DH say. */
static void scan(struct eval *e, uint16_t after, int black, uint16_t dx, uint16_t cx,
                 int save_bp, uint16_t handler)
{
    struct scan s;
    s.e = e;
    s.black = black;
    s.table = black ? 0x0190 : 0x0180;
    s.king = black ? 0x675E : 0x67DE;
    s.ax = handler;             /* Lang's AX: the handler's address */
    s.bx = 0;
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
        WW(0x0700, s.ax);
    }
    s.di = RW(after + 0x3E);    /* the piece's square */

    for (;;) {
        half_line(&s, s.cx);
        half_line(&s, (uint16_t)-s.cx);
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
            uint16_t t = RW(0x0700);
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

void scan_slider(struct eval *e, uint16_t after, int black, enum slider kind)
{
    switch (kind) {
    case BISHOP:
        scan(e, after, black, 0x0110, 0x22, 0, black ? 0x2F6F : 0x2E2E);
        break;
    case QUEEN:
        scan(e, after, black, 0x0402, 0x02, 1, black ? 0x2F77 : 0x2E36);
        break;
    case ROOK:
        scan(e, after, black, 0x1002, 0x02, 1, black ? 0x2F7C : 0x2E3B);
        break;
    }
}
