/* Richard Lang's test whether a side in check has a reply (Psion Chess
 * 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * After a move that gives check, the search asks whether the side in check
 * can get out of it (for mate): check_reply() tries, in an order that
 * depends on the check:
 *
 * - a king move to a square that is not attacked (king_escape(); the king
 *   is taken off its square meanwhile, so that it does not block);
 * - taking the checking piece, with a piece that is not pinned, or with the
 *   king if the piece is not defended (capture_checker());
 * - putting a piece between the king and a checking slider (interpose());
 * - taking a checking pawn en passant.
 *
 * In a double check only the king. A reply is a move: its from-square in
 * the high byte, its to-square in the low byte (+1 for a capture); 0 for
 * none.
 */
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "vars_searcher.h"

/* The squares are int offsets from a8 (vars_position.h); the attack test
 * (psion_engine/attacked.c) takes them as words. */
#define ADDR(s) ((uint16_t)(s))

/* The king's square, kept meanwhile (its low byte is shared with the
 * repetition test's parity in Lang's code). */
static int king_sq(struct psion_position *pos)
{
    return (int16_t)POSV(pos)->king_at;
}

/* The line from one square towards another: the step, and the kinds of pieces
 * that move along it, by their difference. */
static uint16_t line_of(int from, int to)
{
    return (uint16_t)(DATA_LINE_STEP + (uint16_t)(from - to));
}

/* A walk of the attack test from scratch, with the code attacked_by_side()
 * ors the attack count into. */
static struct walk fresh(uint8_t code)
{
    struct walk w;
    w.code = code;
    return w;
}

/* Is the piece on `sq` pinned to its king? */
static int pinned(struct psion_position *pos, int sq)
{
    int king = king_sq(pos);
    uint16_t line = line_of(sq, king);
    int8_t step = (int8_t)data8(line);
    if (step == 0)
        return king == sq;      /* not on a line: the king's square itself */
    uint8_t colour = CELL(pos, king).piece;
    /* From the king to the piece: empty squares only. */
    int at = king;
    for (;;) {
        at += step;
        if (at == sq)
            break;
        if (CELL(pos, at).piece != 0)
            return 0;
    }
    /* Beyond it: an enemy piece that moves along this line. */
    uint8_t code = 0;
    do {
        at += step;
        code = (uint8_t)(code | CELL(pos, at).piece);
    } while (code == 0);
    if (psion_parity(code))
        return 0;
    if (!((colour ^ code) & 0x80))
        return 0;
    return (code & 0x12 & data8((uint16_t)(line + 1))) != 0;
}

/* Can the king step to a square that is not attacked? Its steps: 2, then
 * those of the data (ending in 0). */
static uint16_t king_escape(struct psion_position *pos)
{
    int king = king_sq(pos);
    uint16_t piece = cell_word(pos, king);
    set_cell(pos, king, 0);          /* the king off its square */
    uint8_t code = (uint8_t)piece;
    int black = (code & 0x80) != 0;
    uint16_t steps = DATA_KING_ESCAPES;
    int8_t step = 2;
    for (;;) {
        int to = king + step;
        uint8_t there = CELL(pos, to).piece;
        int free = there == 0 || (!psion_parity(there) && ((there ^ code) & 0x80));
        if (free) {
            /* Attacked? The other side's attack table, then its pieces. */
            if (att_word(pos, !black, to) == 0) {
                struct walk w = fresh(code);
                if (!attacked_by_list(pos, !black, POSV(pos)->head[!black], ADDR(to), &w)) {
                    /* The king can go there. */
                    uint16_t move = (uint16_t)((uint8_t)king << 8 | (uint8_t)to);
                    if (CELL(pos, to).piece != 0)
                        move = (uint16_t)(move + 1);    /* a capture */
                    set_cell(pos, king, piece);
                    return move;
                }
            }
        }
        step = (int8_t)data8(steps++);
        if (step == 0)
            break;
    }
    set_cell(pos, king, piece);      /* the king back */
    return 0;
}

/* Can the piece on `sq` (the checking piece) be taken? */
static uint16_t capture_checker(struct psion_position *pos, int sq)
{
    struct walk w = fresh(0);
    if (!attacked_square(pos, ADDR(sq), &w))
        return 0;
    for (;;) {
        if (!((uint8_t)w.code & 0x3A)) {
            /* Only the king attacks it: if it is not defended. */
            uint8_t king = w.square;
            int black = (CELL(pos, sq).piece & 0x80) != 0;
            if (att_word(pos, black, sq) == 0) {
                struct walk d = fresh((uint8_t)w.code);
                d.code = w.code;
                if (!attacked_by_list(pos, black != 0, POSV(pos)->head[black != 0], ADDR(sq), &d))
                    return (uint16_t)((king << 8 | (uint8_t)sq) + 1);
            }
            return 0;
        }
        /* An attacker that is not the king (on w.square): if it
         * is not pinned. */
        int from = w.square;
        if (!pinned(pos, from))
            return (uint16_t)(((uint8_t)from << 8 | (uint8_t)sq) + 1);
        if (!attacked_more(pos, ADDR(sq), &w))
            return 0;
    }
}

/* A pawn on `at` that can take the checking pawn (on `checker`)
 * en passant, if it moved two squares (its target is the byte at
 * entry+1); `dir` the side's pawn direction. */
static uint16_t en_passant_reply(struct psion_searcher *sr, int at, int checker, int dir, uint16_t entry)
{
    uint8_t code = CELL(sr, at).piece;
    if ((code & 0x38) != 0x28)
        return 0;
    if (!((code ^ (uint8_t)dir) & 0x80))
        return 0;
    if ((uint8_t)(checker + 2 * dir + 1) != ENTRY(sr, entry)->from)
        return 0;
    if (pinned(PSION_POS(sr), at))
        return 0;
    return (uint16_t)(((uint8_t)at << 8 | (uint8_t)(checker + dir)) + 1);
}

/* Can a piece that is not pinned move to the square `at`? (dir:
 * the side's pawn direction, 20h for black, -20h for white.) First a
 * pawn's step from behind (or double step), then any other piece. */
static uint16_t block(struct psion_position *pos, int at, int dir)
{
    int from = at - dir;
    uint8_t code = CELL(pos, from).piece;
    int pawn = 0;
    uint8_t from_byte = 0;
    if (!psion_parity(code)) {
        if ((code & 0x28) == 0x28) {
            from_byte = (uint8_t)from;
            pawn = 1;
        }
    } else {
        /* An empty square: a pawn two squares behind, on its
         * second rank. */
        from -= dir;
        if (!((uint8_t)((uint8_t)from + 0x40) & 0x80)) {
            code = CELL(pos, from).piece;
            if (!psion_parity(code)) {
                from_byte = (uint8_t)((uint8_t)from + 1);
                if ((code & 0x28) == 0x28)
                    pawn = 1;
            }
        }
    }
    if (pawn && ((CELL(pos, from).piece ^ (uint8_t)dir) & 0x80) && !pinned(pos, from))
        return (uint16_t)(from_byte << 8 | (uint8_t)at);
    /* The side's other pieces that attack the square. */
    uint16_t dir_word = (uint16_t)dir;
    struct walk w = fresh((uint8_t)(dir_word & 0x80));
    w.code = (uint16_t)((dir_word & 0xFF00) | (dir_word & 0x80));
    if (!attacked_by_side(pos, ADDR(at), (dir_word & 0x80) != 0, &w))
        return 0;
    for (;;) {
        int sq = w.square;
        if ((CELL(pos, sq).piece & 0x28) != 0x28 && !pinned(pos, sq))
            return (uint16_t)((uint8_t)sq << 8 | (uint8_t)at);
        if (!attacked_more(pos, ADDR(at), &w))
            return 0;
    }
}

/* Can a piece be put between the king and the checking piece (on
 * the move's target, entry+2)? */
static uint16_t interpose(struct psion_searcher *sr, uint16_t entry)
{
    int king = king_sq(PSION_POS(sr));
    int checker = 0xEE & ENTRY(sr, entry)->target;
    int8_t step = (int8_t)data8(line_of(checker, king));
    if (step == 0)
        return 0;               /* not on a line */
    int dir = (CELL(sr, king).piece & 0x80) ? 0x20 : -0x20;
    int at = king + step;
    if (CELL(sr, at).piece == 0) {
        /* The squares between: can a piece go there? */
        do {
            uint16_t move = block(PSION_POS(sr), at, dir);
            if (move)
                return move;
            at += step;
        } while (CELL(sr, at).piece == 0);
        return 0;
    }
    /* The checking piece is next to the king: a pawn may be taken
     * en passant. */
    if ((CELL(sr, at).piece & 0x28) != 0x28)
        return 0;
    uint16_t move = en_passant_reply(sr, at + 2, at, dir, entry);
    if (move)
        return move;
    return en_passant_reply(sr, at - 2, at, dir, entry);
}

/* After the move at `entry`, which gives check, a reply of the
 * side in check, or 0. */
uint16_t check_reply(struct psion_searcher *sr, uint16_t entry)
{
    /* The king of the side to move next (for white's, the high byte is
     * black's king's: 0 for both). */
    uint16_t king = PIECES(sr, 1)->at[15];
    if (!(PSTATE(sr)->side & 0x80))
        king = (uint16_t)((king & 0xFF00) | (uint8_t)PIECES(sr, 0)->at[15]);
    POSV(sr)->king_at = king;
    uint16_t info = entry_info(sr, entry);
    if (info & 0x01)
        return king_escape(PSION_POS(sr));   /* a double check */
    int checker = info & 0xEE;
    uint16_t move;
    if ((uint8_t)(info >> 8) & 0x40) {
        /* The checking piece first: take it, then the king, then
         * between. */
        if ((move = capture_checker(PSION_POS(sr), checker)) != 0)
            return move;
        if ((move = king_escape(PSION_POS(sr))) != 0)
            return move;
        return interpose(sr, entry);
    }
    if ((move = king_escape(PSION_POS(sr))) != 0)
        return move;
    if ((move = interpose(sr, entry)) != 0)
        return move;
    return capture_checker(PSION_POS(sr), 0xEE & ENTRY(sr, entry)->target);
}
