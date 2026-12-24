/* Richard Lang's test whether a square is attacked (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The test walks a side's list of piece squares and asks for each piece
 * whether it attacks the target square. A table by the difference of the
 * two squares gives the step along which the piece could attack and the
 * kinds of pieces that can. A slider's line is followed to see whether it
 * is blocked. A piece whose code has none of the bits 3Ah, the king, ends
 * the list; it attacks a square only if it is not defended (and a defended
 * square ends the walk).
 *
 * The walk (struct walk) gives whether a piece attacks the square, its
 * slot, and where the walk stopped, so that it can go on to a second
 * attacker:
 * - attacked_square(): by the other colour than the piece's on it;
 * - attacked_by_side(): by the colour given;
 * - attacked_by_list(): by the pieces of a list from a slot on;
 * - attacked_more(): on from where the walk stopped;
 * - gives_check(): whether the move at its entry gives check, and double
 *   check: flags written into the entry.
 */
#include "psion_engine.h"
#include "board.h"
#include "vars_searcher.h"

/* One step of the walk. */
struct walker {
    uint16_t at;        /* the next of the list's squares */
    uint16_t target;    /* the square asked about */
    uint16_t line;      /* the piece's square, then its line */
    uint8_t code;       /* the piece's code */
    uint8_t kinds;      /* the kinds of attack on the line */
};

static int result(struct psion_position *pos, struct walk *w, const struct walker *k, int found)
{
    w->found = found;
    w->next = k->at;
    w->code = (uint16_t)(k->kinds << 8 | k->code);
    if (found)
        w->square = (uint8_t)at_word(pos, (uint16_t)(k->at - 2));
    return found;
}

/* The walk; with go_on first whether the list goes on after the piece in
 * `code`. */
static int walk_from(struct psion_position *pos, struct walk *w, struct walker *k, int go_on)
{
    for (;;) {
        if (go_on) {
            k->code &= PIECE_NOT_KING;
            if (k->code == 0)
                return result(pos, w, k, 0);
        }
        go_on = 1;
        /* The next square of the list and the piece on it */
        k->kinds = 0;
        k->code = 0;
        uint16_t sq = at_word(pos, k->at);
        k->at = (uint16_t)(k->at + 2);
        k->line = sq;
        k->code = CELL(pos, (int16_t)sq).piece;
        if (psion_parity(k->code)) {
            go_on = 0;          /* an empty slot */
            continue;
        }
        k->line = (uint16_t)(sq - k->target);
        k->kinds = data_lines[(uint16_t)(k->line + DATA_LINE_KINDS)];
        if (k->kinds == 0)
            continue;
        k->kinds &= k->code;
        if (k->kinds == 0)
            continue;
        k->kinds &= 0x13;
        if (k->kinds == 0) {
            /* A knight (no step) or a pawn (a step) */
            uint8_t step = data_lines[(uint16_t)(k->line + DATA_LINE_STEP)];
            if (step != 0) {
                /* A pawn attacks only forwards: the step's sign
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
                return result(pos, w, k, 1);
            }
            if (k->code & 0x08) {
                go_on = 0;
                continue;
            }
            return result(pos, w, k, 1);
        }
        k->kinds = (uint8_t)(k->kinds - 1);
        if (k->kinds == 0) {
            /* The king: only if the square is not defended. */
            if (ATTACKS(pos, !(k->code & 0x80), (int16_t)k->target).near != 0)
                return result(pos, w, k, 0);
            return result(pos, w, k, 1);
        }
        /* A slider: its line from the piece to the square. */
        uint16_t step = (uint16_t)(int16_t)(int8_t)data_lines[(uint16_t)(k->line + DATA_LINE_STEP)];
        k->line = (uint16_t)(k->line + k->target);
        k->kinds = 0;
        int blocked = 0;
        for (;;) {
            k->line = (uint16_t)(k->line - step);
            if (k->target == k->line)
                break;
            k->kinds = CELL(pos, (int16_t)k->line).piece;
            if (k->kinds != 0) {
                blocked = 1;
                break;
            }
        }
        if (blocked) {
            go_on = 0;
            continue;
        }
        return result(pos, w, k, 1);
    }
}

/* The list of a side (black) from its slot n (its head). */
int attacked_by_list(struct psion_position *pos, int black, int n, uint16_t target, struct walk *w)
{
    struct walker k = { SLOT_AT(black, n),
                        target, 0, (uint8_t)w->code, (uint8_t)(w->code >> 8) };
    return walk_from(pos, w, &k, 0);
}

/* On from where the walk stopped (w->next), after the piece in
 * w->code's low byte. */
int attacked_more(struct psion_position *pos, uint16_t target, struct walk *w)
{
    struct walker k = { w->next, target, 0, (uint8_t)w->code, (uint8_t)(w->code >> 8) };
    return walk_from(pos, w, &k, 1);
}

/* The target, white's pieces asked if `white`, else black's; w->code's low byte
 * is or'ed into black's count. */
int attacked_by_side(struct psion_position *pos, uint16_t target, int white, struct walk *w)
{
    uint16_t at;
    uint8_t low;
    if (white) {
        low = ATTACKS(pos, 0, (int16_t)target).near;
        w->code = (uint16_t)((w->code & 0xFF00) | low);
        if (low == 0)
            return attacked_by_list(pos, 0, POSV(pos)->head[0], target, w);
        at = SLOT_AT(0, POSV(pos)->first[0]);
    } else {
        low = (uint8_t)((uint8_t)w->code | ATTACKS(pos, 1, (int16_t)target).near);
        w->code = (uint16_t)((w->code & 0xFF00) | low);
        at = SLOT_AT(1, POSV(pos)->first[1]);
        if (low == 0)
            return attacked_by_list(pos, 1, POSV(pos)->head[1], target, w);
    }
    /* The squares from there */
    struct walker k = { at, target, 0, (uint8_t)w->code, (uint8_t)(w->code >> 8) };
    return walk_from(pos, w, &k, 0);
}

/* The square `sq`, by the other colour than its piece's. */
int attacked_square(struct psion_position *pos, uint16_t sq, struct walk *w)
{
    uint8_t low = 0x80 & CELL(pos, (int16_t)sq).piece;
    w->code = (uint16_t)((w->code & 0xFF00) | low);
    return attacked_by_side(pos, sq, low != 0, w);
}

/* Whether the move at `entry` gives check, into its entry. */
void gives_check(struct psion_searcher *sr, uint16_t entry)
{
    uint16_t king = PIECES(sr, 1)->at[15];
    if (PSTATE(sr)->side & 0x80)
        king = (uint16_t)((king & 0xFF00) | (uint8_t)PIECES(sr, 0)->at[15]);
    struct walk w = { 0 };
    if (!attacked_square(PSION_POS(sr), king, &w)) {
        ENTRY(sr, entry)->target = 1;
        return;
    }
    ENTRY(sr, entry)->flags |= ENTRY_CHECK;
    ENTRY(sr, entry)->target = w.square;
    if (!attacked_more(PSION_POS(sr), king, &w))
        return;
    ENTRY(sr, entry)->target = 1;
}
