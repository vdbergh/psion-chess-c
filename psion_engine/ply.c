/* Per-ply helpers of Richard Lang's search (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * - new_bound(): a score better than the ply's bound: the new bound, the
 *   move as the ply's killer and as its line (see psion_engine/lines.c);
 * - ply_schedule(): the routine of each ply for the next iteration, by the
 *   iteration's step;
 * - move_possible(): whether a move can be played in the position. For the
 *   killers and the move back (psion_engine/makemove.c).
 */
#include "psion_engine.h"
#include "search.h"
#include "vars_searcher.h"

/* A score (minus `score`) better than the bound BOUND(bound_p2): the new
 * bound, and the move at `entry` as the ply's killer (if quiet) and, below
 * the counter 11h, as its line, the line of the next ply empty. Returns what
 * the search keeps as the score: minus the score, or the move, or below the
 * counter 11h the ply. */
uint16_t new_bound(struct psion_searcher *sr, uint16_t score, uint16_t bound_p2, uint16_t entry)
{
    uint16_t v = (uint16_t)-score;
    if (v <= BOUND(sr, bound_p2))
        return v;
    BOUND(sr, bound_p2) = v;
    uint16_t ply = PLY2(sr);
    uint16_t move = entry_move(sr, entry);
    if ((ENTRY(sr, entry)->flags & ENTRY_PHASE) == 0)
        KILLER(sr, ply) = move;
    long_line_bound(sr, ply, move);
    if (ply < 0x11) {
        uint16_t *line = LINE(sr, ply);
        line[0] = move;
        line[1] = 0;
        line[9] = 0;                    /* the next ply's line */
        return ply;
    }
    return move;
}

/* The routine of each ply for the next iteration, by its step. With a step
 * not a multiple of 4: the step's plies (its bits 1Ch) from the row of the
 * data's table for the step's low bits, the plies beyond them only evaluated,
 * and three more. Else (the even steps) the routines of those, which the
 * engine does not have. */
void ply_schedule(struct psion_searcher *sr)
{
    uint8_t step = STATE(sr)->step;
    unsigned p2 = 2;                    /* from the root's */
    uint8_t plies = step & 0x1C;
    if (step & 0x03) {
        STATE(sr)->sorted_plies = (uint8_t)(plies);
        uint16_t row = (uint16_t)(DATA_STEP_PLIES + ((step & 0x03) << 4));
        uint16_t from = (uint16_t)(row - (uint16_t)(plies - 8));
        for (int k = 0; k < 16; k++, p2 += 2) {
            uint16_t w = data_word(data_search, from);
            from = (uint16_t)(from + 2);
            PLY_ROUTINE(sr, p2) = from <= row ? ROUTINE_DEEPER : w;
        }
        for (int k = 0; k < 3; k++, p2 += 2, from = (uint16_t)(from + 2))
            PLY_ROUTINE(sr, p2) = data_word(data_search, from);
        return;
    }

    for (int k = 0; k < plies / 2; k++, p2 += 2)
        PLY_ROUTINE(sr, p2) = ROUTINE_EVEN_DEEPER;
    STATE(sr)->sorted_plies = (uint8_t)(plies ? 2 : 0);
    PLY_ROUTINE(sr, p2) = ROUTINE_EVEN_LAST;
    PLY_ROUTINE(sr, p2 + 2) = ROUTINE_EVEN_BEYOND;
}

/* Whether the move (from-square high, to-square low, with the bits 11h for
 * the special moves) can be played in the position: by the side to move,
 * along the table of lines (the step, and the kinds of pieces that move by
 * the squares' difference), to an empty square or onto an enemy piece (bit 0
 * of the to-square: a capture), a pawn's moves, castling and the double step. */

/* At the square `to`: empty and the move's to square as it
 * is (no capture), or an enemy piece and a capture. */
static int arrive(struct psion_position *pos, int to, uint8_t to_byte, uint8_t piece)
{
    uint8_t there = CELL(pos, to).piece;
    if (there == 0)
        return (uint8_t)to == to_byte;
    if ((uint8_t)to == to_byte)
        return 0;
    return ((there ^ piece) & 0x80) != 0;
}

/* The piece from `from` to `to`, by the table. */
static int by_table(struct psion_searcher *sr, int from, int to, uint8_t piece, uint16_t move)
{
    uint8_t to_byte = (uint8_t)move, from_byte = (uint8_t)(move >> 8);
    uint16_t t = (uint16_t)(DATA_LINE_KINDS + to - from);
    uint8_t kinds = data_lines[t];
    uint8_t sliding = piece & PIECE_SLIDES;
    if (sliding) {
        /* A slider: the squares between empty. */
        if (!(kinds & sliding))
            return 0;
        int step = (int8_t)data_lines[t - 1];
        for (int at = from + step;; at += step) {
            if (at == to)
                return arrive(PSION_POS(sr), to, to_byte, piece);
            if (CELL(sr, at).piece != 0)
                return 0;
        }
    }
    if (!(piece & kinds))
        return 0;
    if (!(piece & 0x1A)) {
        if (!(piece & 0x01)) {
            /* A knight: no step between the squares */
            if (data_lines[t - 1] != 0)
                return 0;
            return arrive(PSION_POS(sr), to, to_byte, piece);
        }
        /* The king: to a square the other side does not attack. */
        if (att_word(PSION_POS(sr), !(piece & 0x80), to) != 0)
            return 0;
        return arrive(PSION_POS(sr), to, to_byte, piece);
    }
    /* A pawn: forwards for its side. */
    if (!((data_lines[t - 1] ^ piece) & 0x80))
        return 0;
    if ((uint8_t)to == to_byte) {
        /* a step straight on, to an empty square */
        if ((kinds & 0x22) != 0x22)
            return 0;
        return CELL(sr, to).piece == 0;
    }
    /* A capture, or en passant to an empty square */
    if ((kinds & 0x30) != 0x30)
        return 0;
    uint8_t there = CELL(sr, to).piece;
    if (there != 0)
        return ((there ^ piece) & 0x80) != 0;
    if (!((uint8_t)(0x40 + from_byte) & 0x80))
        return 0;
    uint8_t beside = (uint8_t)((to & 0x0E) + (from_byte & 0xE0));
    uint16_t last = emove(&STATE(sr)->last);
    if (!((last >> 8) & 0x01))
        return 0;               /* the last move not a double step */
    return (uint8_t)last == beside;
}

/* Castling: the squares between empty and not attacked by the
 * other side, the rook in place and unmoved. */
static int castling(struct psion_searcher *sr, int from, int to, uint8_t piece, uint16_t move)
{
    uint8_t to_byte = (uint8_t)move, from_byte = (uint8_t)(move >> 8);
    if (from_byte & 0x10)
        return 0;
    if ((uint8_t)to != to_byte)
        return 0;
    if (STATE(sr)->last.flags & ENTRY_CHECK)
        return 0;               /* in check */
    int other = !(piece & 0x80);
#define FREE(sr, sq) ((cell_word(PSION_POS(sr), sq) | att_word(PSION_POS(sr), other, sq)) == 0)
    int rook;
    if (to_byte < from_byte) {
        /* the queen's side */
        if (!FREE(sr, from - 2) || from - 4 != to)
            return 0;
        if (!FREE(sr, from - 4))
            return 0;
        if (cell_word(PSION_POS(sr), from - 6) != 0)
            return 0;
        rook = from - 8;
    } else {
        if (!FREE(sr, from + 2) || from + 4 != to)
            return 0;
        if (!FREE(sr, from + 4))
            return 0;
        rook = from + 6;
    }
#undef FREE
    /* The rook, unmoved */
    uint8_t code = CELL(sr, rook).piece;
    return is_unmoved_rook(code);
}

/* A special move: castling, or a pawn's double step. */
static int special(struct psion_searcher *sr, int from, uint8_t piece, uint16_t move)
{
    uint8_t to_byte = (uint8_t)move, from_byte = (uint8_t)(move >> 8);
    int to = to_byte & 0xEE;
    if ((piece & 0x3E) == 0)
        return castling(sr, from, to, piece, move);
    if (!is_pawn(piece))
        return 0;
    if ((uint8_t)(0x40 + from_byte) & 0x80)
        return 0;
    int two = from + ((piece & 0x80) ? 0x40 : -0x40);
    uint8_t code = CELL(sr, two).piece;
    if (!psion_parity(code))
        return 0;
    if (code != 0)
        return by_table(sr, from, to, piece, move);
    if (to != two)
        return 0;
    if (from_byte & 0x10)
        return 0;
    int between = from + (two - from) / 2;
    if (CELL(sr, between).piece != 0)
        return 0;
    return to_byte == (uint8_t)to;
}

int move_possible(struct psion_searcher *sr, uint16_t move)
{
    uint8_t from_byte = (uint8_t)(move >> 8);
    int from = from_byte & 0xEE;
    uint8_t piece = CELL(sr, from).piece;
    if (piece == 0)
        return 0;
    if ((PSTATE(sr)->side ^ piece) & 0x80)
        return 0;
    if ((uint8_t)from != from_byte)
        return special(sr, from, piece, move);
    return by_table(sr, from, (uint8_t)move & 0xEE, piece, move);
}
