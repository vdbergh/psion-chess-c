/* Richard Lang's test whether a square is attacked (Psion Chess 2.13,
 * 0259:1B1D..1BED: the entries 1B1D, 1B46, 1B4B, 1B69 and 1B6F),
 * rewritten by hand from the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The test walks a side's list of piece squares (the words at [slot+40h]
 * of the piece lists, see docs/porting/stack.md, pattern 2) and asks for each
 * piece whether it attacks the target square. The table at 055C/055D,
 * indexed by the piece's square minus the target, gives the step along
 * which the piece could attack (055C) and the kinds of pieces that can
 * (055D). A slider's line is followed to see whether it is blocked. A
 * piece whose code has none of the bits 3Ah ends the list (after it,
 * the walk stops); a king attacks a square only if it is not defended
 * (and a defended square ends the walk).
 *
 * The walk (struct walk) gives whether a piece attacks the square, its
 * code and its square, and where the walk stopped, so that it can go on
 * to a second attacker (1B6F). The entries:
 *   1B46  attacked_square(): whose pieces from the colour on it
 *   1B4B  attacked_by_side(): the colour given
 *   1B69  attacked_by_list(): the list from its head (40h on is the
 *         squares)
 *   1B6F  attacked_more(): on from where the walk stopped (a second one)
 *   1B1D  gives_check(): whether the move at its entry gives check, and
 *         double check: flags written into the entry
 * The walk (struct walk) gives whether a piece attacks, its slot, and
 * what the next walk (1B6F, 1B4B) starts from: where it stopped and CL
 * (Lang's zero flag at the return is clear exactly when a piece
 * attacks).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* One step of the walk: what Lang's code keeps in its registers, by name. */
struct walker {
    uint16_t at;        /* SI: the next of the list's squares */
    uint16_t target;    /* BX */
    uint16_t line;      /* DI: the piece's square, then its line */
    uint8_t code;       /* CL: the piece's code */
    uint8_t kinds;      /* CH */
};

static int result(struct psion_position *eng, struct walk *w, const struct walker *k, int found)
{
    w->found = found;
    w->next = k->at;
    w->cx = (uint16_t)(k->kinds << 8 | k->code);
    if (found)
        w->slot = (uint8_t)at_word(eng, (uint16_t)(k->at - 2));
    return found;
}

/* The walk from 1B76 (go_on 0) or 1B71 (go_on 1: first, whether the
 * list goes on after the piece in code). 1BA8: none attacks the square;
 * 1BCF and the like: one does (Lang's ZF is clear exactly then). */
static int walk_from(struct psion_position *eng, struct walk *w, struct walker *k, int go_on)
{
    for (;;) {
        if (go_on) {
            /* 1B71 */
            k->code &= 0x3A;
            if (k->code == 0)
                return result(eng, w, k, 0);
        }
        go_on = 1;
        /* 1B76: the next square of the list and the piece on it */
        k->kinds = 0;
        k->code = 0;
        uint16_t sq = at_word(eng, k->at);
        k->at = (uint16_t)(k->at + 2);
        k->line = sq;
        k->code = CELL(eng, (int16_t)sq).piece;
        if (psion_parity[k->code]) {
            go_on = 0;          /* an empty slot */
            continue;
        }
        k->line = (uint16_t)(sq - k->target);
        k->kinds = data8((uint16_t)(k->line + 0x055D));
        if (k->kinds == 0)
            continue;
        k->kinds &= k->code;
        if (k->kinds == 0)
            continue;
        k->kinds &= 0x13;
        if (k->kinds == 0) {
            /* 1BC2: a knight (no step) or a pawn (a step) */
            uint8_t step = data8((uint16_t)(k->line + 0x055C));
            if (step != 0) {
                /* 1BAD: a pawn attacks only forwards: the step's sign
                 * against its colour. */
                if (!(k->code & 0x08)) {
                    go_on = 0;
                    continue;
                }
                uint8_t v = (uint8_t)(step ^ k->code);
                if ((v & 0x40) || (v & 0x03) == 0) {
                    go_on = 0;
                    continue;
                }
                return result(eng, w, k, 1);
            }
            if (k->code & 0x08) {
                go_on = 0;
                continue;
            }
            return result(eng, w, k, 1);
        }
        k->kinds = (uint8_t)(k->kinds - 1);
        if (k->kinds == 0) {
            /* 1BD7: the king: only if the square is not defended. */
            if (ATTACKS(eng, !(k->code & 0x80), (int16_t)k->target).near != 0)
                return result(eng, w, k, 0);
            return result(eng, w, k, 1);
        }
        /* 1B93: a slider: its line from the piece to the square. */
        uint16_t step = (uint16_t)(int16_t)(int8_t)data8((uint16_t)(k->line + 0x055C));
        k->line = (uint16_t)(k->line + k->target);
        k->kinds = 0;
        int blocked = 0;
        for (;;) {
            k->line = (uint16_t)(k->line - step);
            if (k->target == k->line)
                break;
            k->kinds = CELL(eng, (int16_t)k->line).piece;
            if (k->kinds != 0) {
                blocked = 1;
                break;
            }
        }
        if (blocked) {
            go_on = 0;
            continue;
        }
        return result(eng, w, k, 1);         /* 1BCF */
    }
}

/* 1B69: the list of a side (black) from its slot n (its head). */
int attacked_by_list(struct psion_position *eng, int black, int n, uint16_t target, struct walk *w)
{
    struct walker k = { SLOT_AT(black, n),
                        target, 0, (uint8_t)w->cx, (uint8_t)(w->cx >> 8) };
    return walk_from(eng, w, &k, 0);
}

/* 1B6F: on from where the walk stopped (w->next), after the piece in
 * w->cx's low byte. */
int attacked_more(struct psion_position *eng, uint16_t target, struct walk *w)
{
    struct walker k = { w->next, target, 0, (uint8_t)w->cx, (uint8_t)(w->cx >> 8) };
    return walk_from(eng, w, &k, 1);
}

/* 1B4B: the target, white's pieces asked if `white` (Lang's ZF clear:
 * the piece on it is black), else black's; w->cx's low byte as Lang's
 * CL (or'ed into black's count). */
int attacked_by_side(struct psion_position *eng, uint16_t target, int white, struct walk *w)
{
    uint16_t at;
    uint8_t cl;
    if (white) {
        cl = ATTACKS(eng, 0, (int16_t)target).near;
        w->cx = (uint16_t)((w->cx & 0xFF00) | cl);
        if (cl == 0)
            return attacked_by_list(eng, 0, POSV(eng)->head[0], target, w);
        at = SLOT_AT(0, POSV(eng)->first[0]);
    } else {
        cl = (uint8_t)((uint8_t)w->cx | ATTACKS(eng, 1, (int16_t)target).near);
        w->cx = (uint16_t)((w->cx & 0xFF00) | cl);
        at = SLOT_AT(1, POSV(eng)->first[1]);
        if (cl == 0)
            return attacked_by_list(eng, 1, POSV(eng)->head[1], target, w);
    }
    /* 1B6B: the squares from there */
    struct walker k = { at, target, 0, (uint8_t)w->cx, (uint8_t)(w->cx >> 8) };
    return walk_from(eng, w, &k, 0);
}

/* 1B46: the square `sq`, by the other colour than its piece's. */
int attacked_square(struct psion_position *eng, uint16_t sq, struct walk *w)
{
    uint8_t cl = 0x80 & CELL(eng, (int16_t)sq).piece;
    w->cx = (uint16_t)((w->cx & 0xFF00) | cl);
    return attacked_by_side(eng, sq, cl != 0, w);
}

/* 1B1D for the game loop: whether the move at `entry` gives check, into
 * its entry. */
void gives_check(struct psion_searcher *eng, uint16_t entry)
{
    uint16_t king = PIECES(eng, 1)->at[15];
    if (PSTATE(eng)->side & 0x80)
        king = (uint16_t)((king & 0xFF00) | (uint8_t)PIECES(eng, 0)->at[15]);
    struct walk w = { 0 };
    if (!attacked_square(PSION_POS(eng), king, &w)) {
        ENTRY(eng, entry)->target = 1;
        return;
    }
    ENTRY(eng, entry)->flags |= 0x80;
    ENTRY(eng, entry)->target = w.slot;
    if (!attacked_more(PSION_POS(eng), king, &w))
        return;
    ENTRY(eng, entry)->target = 1;
}
