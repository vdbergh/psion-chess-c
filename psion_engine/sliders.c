/* Richard Lang's evaluation of the sliding pieces (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Each piece's lines are scanned: the bishop's diagonals (steps 22h and
 * 1Eh), the rook's rank (step 2), then its file (20h), the queen's rank,
 * file and diagonals.
 *
 * Along each half-line the scan:
 * - counts the empty squares in the score (up for white, down for black);
 * - adds the piece's weight (1 for a bishop, 10h for a rook, 4 for a queen)
 *   to its side's sliders' attacks (RAYS) at the first piece it meets, and
 *   at the pieces behind it, as long as they move along the line too
 *   (x-rays);
 * - behind an enemy piece, looks for a second enemy piece that the first is
 *   pinned to or skewers. If it finds one, it gives a bonus of 2 and adds
 *   the pin (the first piece's square and the step) to the list for the end
 *   of the evaluation.
 *
 * Along the rank, the empty squares the rook and the queen count do not go
 * into the score: it is kept apart meanwhile (with the bonuses).
 */
#include "psion_engine.h"
#include "eval.h"
#include "vars_position.h"

/* Whether a byte has even parity, as Lang's code tests it. The board's border
 * squares have even parity, pieces odd. */
#define EVEN(x) (psion_parity((uint8_t)(x)))

struct scan {
    struct eval *e;
    int black;          /* which side's piece */
    uint8_t king;       /* the enemy king's square */
    uint16_t step;      /* the step of the line scanned */
    uint16_t score;     /* the evaluation's score, as the scan moves it */
    int sq;             /* the square reached */
    uint8_t kinds;      /* the kinds of pieces that move along such lines */
    uint8_t weight;     /* what the piece adds to the rays' counts: 01h a
                           bishop, 04h a queen, 10h a rook */
    int from;           /* the piece's square */
};

/* A piece of the scanning side: bit 7 clear for white, set for black. */
static int own(const struct scan *s, uint8_t piece)
{
    return s->black ? (piece & 0x80) != 0 : (piece & 0x80) == 0;
}

static void count(struct scan *s)
{
    s->score = (uint16_t)(s->black ? s->score - 1 : s->score + 1);
}

static void add_attack(struct psion_position *pos, struct scan *s, int xray)
{
    struct ray *r = &RAYS(pos, s->black, s->sq);
    if (xray)
        r->xray = (uint8_t)(r->xray + s->weight);
    else
        r->first = (uint8_t)(r->first + s->weight);
}

/* The next square in direction d that is not empty; counts the empty ones if
 * `counting`. Returns its contents. */
static uint8_t next_piece(struct psion_position *pos, struct scan *s, int d, int counting)
{
    uint8_t piece;
    for (;;) {
        s->sq += d;
        piece = CELL(pos, s->sq).piece;
        if (piece != 0)
            return piece;
        if (counting)
            count(s);
    }
}

/* On through a piece (its contents `piece`) as long as it moves along the line
 * too: an x-ray to the next. */
static void xray(struct psion_position *pos, struct scan *s, int d, uint8_t piece)
{
    while (piece & s->kinds) {
        count(s);
        piece = next_piece(pos, s, d, 1);
        if (EVEN(piece))
            return;                     /* the border */
        add_attack(pos, s, 1);
    }
}

/* The bonus for a pin or a skewer. */
static void bonus(struct psion_position *pos, struct scan *s)
{
    s->score = (uint16_t)(s->black ? s->score - 2 : s->score + 2);
    SCRATCH(pos)->slider = (uint16_t)(SCRATCH(pos)->slider + (s->black ? -2 : 2));
}

/* An item for the end of the evaluation: the pinned piece's square and
 * the step. */
static void add_pin(struct psion_position *pos, struct scan *s, uint8_t pinned)
{
    if (s->e->nitems >= EVAL_ITEMS)
        position_fault(pos, "evaluation: too many pins");
    s->e->items[s->e->nitems++] = (uint16_t)(pinned << 8 | (uint8_t)s->step);
}

/* One half-line from the piece's square, in direction d. */
static void half_line(struct psion_position *pos, struct scan *s, int d)
{
    s->sq = s->from + d;
    uint8_t piece = CELL(pos, s->sq).piece;
    if (piece == 0) {
        count(s);
        piece = next_piece(pos, s, d, 1);
    }
    if (EVEN(piece))
        return;                         /* the border */
    add_attack(pos, s, 0);
    if (own(s, piece)) {
        xray(pos, s, d, piece);
        return;
    }

    /* An enemy piece. */
    uint8_t enemy = (uint8_t)s->sq;
    if (piece & s->kinds) {
        /* x-ray through it. */
        count(s);
        piece = next_piece(pos, s, d, 1);
        if (EVEN(piece))
            return;
        add_attack(pos, s, 1);
        if (own(s, piece) || (piece & s->kinds)) {
            xray(pos, s, d, piece);
        } else if (piece & 1) {
            add_pin(pos, s, enemy);
            bonus(pos, s);
        }
        return;
    }
    /* What is behind it. */
    piece = next_piece(pos, s, d, 0);
    if (EVEN(piece) || own(s, piece))
        return;
    if (enemy == s->king) {
        add_attack(pos, s, 0);          /* the king: a skewer */
        bonus(pos, s);
    } else if (piece & 1) {
        if (!((piece & 2) && s->weight == 0x04))
            add_pin(pos, s, enemy);
        bonus(pos, s);
    }
}

/* The piece's lines in turn, from the first step on. */
static void scan(struct psion_position *pos, struct eval *e, int n, int black, uint8_t weight,
                 uint8_t kinds, uint16_t step, int save_score)
{
    struct scan s;
    s.e = e;
    s.black = black;
    s.king = (uint8_t)SQUARE_OF(pos, !black, 15);
    s.sq = 0;
    s.score = e->score;
    s.kinds = kinds;
    s.weight = weight;
    s.step = step;
    if (save_score) {
        /* Along the rank, the count is dropped; the score is kept apart. */
        SCRATCH(pos)->slider = s.score;
    }
    s.from = SQUARE_OF(pos, black, n);

    for (;;) {
        half_line(pos, &s, (int16_t)s.step);
        half_line(pos, &s, -(int16_t)s.step);
        uint8_t low = (uint8_t)(s.step - 4);
        s.step = (uint16_t)((s.step & 0xFF00) | low);
        if (EVEN(low))
            continue;           /* the second diagonal (1Eh) */
        if (!(low & 0x80))
            break;              /* done */
        s.step = (uint16_t)(s.step - 1);
        if (!EVEN(s.step)) {
            /* After the rank: the file, with the score back. */
            s.step = 0xFFE0;
            s.score = SCRATCH(pos)->slider;
            continue;
        }
        /* After the file: the queen goes on with the diagonals. */
        if (s.weight == 0x10)
            break;              /* the rook: done */
        s.kinds = 0x10;
        s.step = 0x22;
    }
    e->score = s.score;
}

void scan_slider(struct psion_position *pos, struct eval *e, int n, int black, enum slider kind)
{
    switch (kind) {
    case BISHOP:
        scan(pos, e, n, black, 0x01, 0x10, 0x22, 0);
        break;
    case QUEEN:
        scan(pos, e, n, black, 0x04, 0x02, 0x02, 1);
        break;
    case ROOK:
        scan(pos, e, n, black, 0x10, 0x02, 0x02, 1);
        break;
    }
}
