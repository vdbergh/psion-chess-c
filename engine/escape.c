/* Richard Lang's test whether a side in check has a reply (Psion Chess
 * 2.13, 0259:206B..223C: the entries 206B, 20B2, 2117, 2162, 21BA,
 * 2211 and 223D), rewritten by hand from the lifted code
 * (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * After a move that gives check (its entry in the move list), the
 * search asks whether the side in check can get out of it (for mate):
 *
 *   206B  any reply, trying the ways below in an order that depends on
 *         the check (a double check: only the king)
 *   20B2  a king move to a square that is not attacked (the king is
 *         taken off its square meanwhile, so that it does not block)
 *   2117  taking the checking piece, with a piece that is not pinned,
 *         or with the king if the piece is not defended
 *   21BA  putting a piece between the king and a checking slider
 *   2211  taking a checking pawn en passant
 *   223D  whether a piece that is not pinned can move to a square
 *   2162  whether the piece on a square is pinned to its king
 *
 * The king's square is kept at 5A4C meanwhile. A reply is a move: its
 * from square's low byte in the high byte, its to square's in the low
 * byte (+1 for a capture); 0 for none.
 *
 * Only the search calls 206B (check_reply(): the move's entry, the
 * reply or 0).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* The squares are int offsets from a8 (psion_vars.h); the attack test
 * (engine/attacked.c) still takes Lang's board addresses. */
#define ADDR(s) ((uint16_t)(s))

/* The king's square, kept at 5A4C meanwhile (Lang kept its board
 * address: the low byte, which the repetition test shares, is the
 * same). */
static int king_sq(struct psion_position *eng)
{
    return (int16_t)POSV(eng)->king_at;
}

/* The step from one square towards another (the table at 055C, by
 * their difference), and the kinds of pieces that move along it
 * (055D). */
static uint16_t line_of(int from, int to)
{
    return (uint16_t)(0x055C + (uint16_t)(from - to));
}

/* A walk of the attack test from scratch, with Lang's CL (1B4B ors the
 * attack count into it). */
static struct walk fresh(uint8_t cl)
{
    struct walk w;
    w.cx = cl;
    return w;
}

/* 2162: is the piece on `sq` pinned to its king (at 5A4C)? */
static int pinned(struct psion_position *eng, int sq)
{
    int king = king_sq(eng);
    uint16_t line = line_of(sq, king);
    int8_t step = (int8_t)data8(line);
    if (step == 0)
        return king == sq;      /* not on a line: the king's square itself */
    uint8_t colour = CELL(eng, king).piece;
    /* From the king to the piece: empty squares only. */
    int at = king;
    for (;;) {
        at += step;
        if (at == sq)
            break;
        if (CELL(eng, at).piece != 0)
            return 0;
    }
    /* Beyond it: an enemy piece that moves along this line. */
    uint8_t code = 0;
    do {
        at += step;
        code = (uint8_t)(code | CELL(eng, at).piece);
    } while (code == 0);
    if (psion_parity[code])
        return 0;
    if (!((colour ^ code) & 0x80))
        return 0;
    return (code & 0x12 & data8((uint16_t)(line + 1))) != 0;
}

/* 20B2: can the king step to a square that is not attacked? Its steps:
 * 2, then the bytes at 067A (ending in 0). */
static uint16_t king_escape(struct psion_position *eng)
{
    int king = king_sq(eng);
    uint16_t piece = cell_word(eng, king);
    set_cell(eng, king, 0);          /* the king off its square */
    uint8_t cl = (uint8_t)piece;
    int black = (cl & 0x80) != 0;
    uint16_t steps = 0x067A;
    int8_t step = 2;
    for (;;) {
        int to = king + step;
        uint8_t there = CELL(eng, to).piece;
        int free = there == 0 || (!psion_parity[there] && ((there ^ cl) & 0x80));
        if (free) {
            /* Attacked? The other side's attack table, then its pieces
             * (1B69). */
            if (att_word(eng, !black, to) == 0) {
                struct walk w = fresh(cl);
                if (!attacked_by_list(eng, !black, POSV(eng)->head[!black], ADDR(to), &w)) {
                    /* 2103: the king can go there. */
                    uint16_t move = (uint16_t)((uint8_t)king << 8 | (uint8_t)to);
                    if (CELL(eng, to).piece != 0)
                        move = (uint16_t)(move + 1);    /* a capture */
                    set_cell(eng, king, piece);
                    return move;
                }
            }
        }
        step = (int8_t)data8(steps++);
        if (step == 0)
            break;
    }
    set_cell(eng, king, piece);      /* the king back */
    return 0;
}

/* 2117: can the piece on `sq` (the checking piece) be taken? */
static uint16_t capture_checker(struct psion_position *eng, int sq)
{
    struct walk w = fresh(0);
    if (!attacked_square(eng, ADDR(sq), &w))
        return 0;
    for (;;) {
        if (!((uint8_t)w.cx & 0x3A)) {
            /* 2137: only the king attacks it: if it is not defended. */
            uint8_t king = w.slot;
            int black = (CELL(eng, sq).piece & 0x80) != 0;
            if (att_word(eng, black, sq) == 0) {
                struct walk d = fresh((uint8_t)w.cx);
                d.cx = w.cx;
                if (!attacked_by_list(eng, black != 0, POSV(eng)->head[black != 0], ADDR(sq), &d))
                    return (uint16_t)((king << 8 | (uint8_t)sq) + 1);
            }
            return 0;
        }
        /* An attacker that is not the king (w.slot: its square): if it
         * is not pinned. */
        int from = w.slot;
        if (!pinned(eng, from))
            return (uint16_t)(((uint8_t)from << 8 | (uint8_t)sq) + 1);
        if (!attacked_more(eng, ADDR(sq), &w))
            return 0;
    }
}

/* 2211: a pawn on `at` that can take the checking pawn (on `checker`)
 * en passant, if it moved two squares (its target is the byte at
 * entry+1); `dir` the side's pawn direction. */
static uint16_t en_passant_reply(struct psion_searcher *eng, int at, int checker, int dir, uint16_t entry)
{
    uint8_t code = CELL(eng, at).piece;
    if ((code & 0x38) != 0x28)
        return 0;
    if (!((code ^ (uint8_t)dir) & 0x80))
        return 0;
    if ((uint8_t)(checker + 2 * dir + 1) != ENTRY(eng, entry)->from)
        return 0;
    if (pinned(PSION_POS(eng), at))
        return 0;
    return (uint16_t)(((uint8_t)at << 8 | (uint8_t)(checker + dir)) + 1);
}

/* 223D: can a piece that is not pinned move to the square `at`? (dir:
 * the side's pawn direction, 20h for black, -20h for white.) First a
 * pawn's step from behind (or double step), then any other piece. */
static uint16_t block(struct psion_position *eng, int at, int dir)
{
    int from = at - dir;
    uint8_t code = CELL(eng, from).piece;
    int pawn = 0;
    uint8_t dh = 0;
    if (!psion_parity[code]) {
        if ((code & 0x28) == 0x28) {
            dh = (uint8_t)from;
            pawn = 1;
        }
    } else {
        /* 225F: an empty square: a pawn two squares behind, on its
         * second rank. */
        from -= dir;
        if (!((uint8_t)((uint8_t)from + 0x40) & 0x80)) {
            code = CELL(eng, from).piece;
            if (!psion_parity[code]) {
                dh = (uint8_t)((uint8_t)from + 1);
                if ((code & 0x28) == 0x28)
                    pawn = 1;
            }
        }
    }
    if (pawn && ((CELL(eng, from).piece ^ (uint8_t)dir) & 0x80) && !pinned(eng, from))
        return (uint16_t)(dh << 8 | (uint8_t)at);
    /* 2277: the side's other pieces that attack the square. */
    uint16_t dx = (uint16_t)dir;        /* Lang's DX */
    struct walk w = fresh((uint8_t)(dx & 0x80));
    w.cx = (uint16_t)((dx & 0xFF00) | (dx & 0x80));
    if (!attacked_by_side(eng, ADDR(at), (dx & 0x80) != 0, &w))
        return 0;
    for (;;) {
        int sq = w.slot;
        if ((CELL(eng, sq).piece & 0x28) != 0x28 && !pinned(eng, sq))
            return (uint16_t)((uint8_t)sq << 8 | (uint8_t)at);
        if (!attacked_more(eng, ADDR(at), &w))
            return 0;
    }
}

/* 21BA: can a piece be put between the king and the checking piece (on
 * the move's target, entry+2)? */
static uint16_t interpose(struct psion_searcher *eng, uint16_t entry)
{
    int king = king_sq(PSION_POS(eng));
    int checker = 0xEE & ENTRY(eng, entry)->target;
    int8_t step = (int8_t)data8(line_of(checker, king));
    if (step == 0)
        return 0;               /* not on a line */
    int dir = (CELL(eng, king).piece & 0x80) ? 0x20 : -0x20;
    int at = king + step;
    if (CELL(eng, at).piece == 0) {
        /* The squares between: can a piece go there? */
        do {
            uint16_t move = block(PSION_POS(eng), at, dir);
            if (move)
                return move;
            at += step;
        } while (CELL(eng, at).piece == 0);
        return 0;
    }
    /* 21FA: the checking piece is next to the king: a pawn may be taken
     * en passant. */
    if ((CELL(eng, at).piece & 0x28) != 0x28)
        return 0;
    uint16_t move = en_passant_reply(PSION_SEARCH(eng), at + 2, at, dir, entry);
    if (move)
        return move;
    return en_passant_reply(PSION_SEARCH(eng), at - 2, at, dir, entry);
}

/* 206B: after the move at `entry`, which gives check, a reply of the
 * side in check, or 0. */
uint16_t check_reply(struct psion_searcher *eng, uint16_t entry)
{
    /* The king of the side to move next (Lang's mov ax,[67DE] keeps its
     * high byte for the white king's square). */
    uint16_t king = PIECES(eng, 1)->at[15];
    if (!(PSTATE(eng)->side & 0x80))
        king = (uint16_t)((king & 0xFF00) | (uint8_t)PIECES(eng, 0)->at[15]);
    POSV(eng)->king_at = king;
    uint16_t cx = entry_info(eng, entry);
    if (cx & 0x01)
        return king_escape(PSION_POS(eng));   /* a double check */
    int checker = cx & 0xEE;
    uint16_t move;
    if ((uint8_t)(cx >> 8) & 0x40) {
        /* The checking piece first: take it, then the king, then
         * between. */
        if ((move = capture_checker(PSION_POS(eng), checker)) != 0)
            return move;
        if ((move = king_escape(PSION_POS(eng))) != 0)
            return move;
        return interpose(PSION_SEARCH(eng), entry);
    }
    if ((move = king_escape(PSION_POS(eng))) != 0)
        return move;
    if ((move = interpose(PSION_SEARCH(eng), entry)) != 0)
        return move;
    return capture_checker(PSION_POS(eng), 0xEE & ENTRY(eng, entry)->target);
}

