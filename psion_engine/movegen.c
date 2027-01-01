/* Richard Lang's move generator (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * It fills the current ply's move list with the moves of the side to move:
 *
 * - The list is an array of entries {move, info} (vars_searcher.h). It is
 *   filled downwards from the ply's base (LIST_BASE) and ends with {0, 0}.
 *   Where it ends becomes the next ply's base.
 * - A move is from-square << 8 | to-square. The to-square is odd for a
 *   capture. The from-square is changed for special moves (a double step
 *   and castling: + 1; promotions: + 0, 1, 10h, 11h).
 * - The pieces are visited in the order of the side's piece list, by the
 *   handler in each slot. The king's comes last and ends the list.
 * - Two moves can be left out (gen_moves_except(): the moves the search has
 *   already tried).
 */
#include "psion_engine.h"
#include "moves.h"
#include "vars_searcher.h"

/* Whether a byte has even parity, as Lang's code tests it. */
#define EVEN(x) (psion_parity((uint8_t)(x)))

/* The board's border squares have even parity, pieces odd; bit 7 is the
 * colour. */
#define BORDER(x) EVEN(x)

struct gen {
    uint16_t list;      /* the end of the move list */
    uint16_t skip1;     /* a move to leave out */
    uint8_t side;       /* 20h when black is to move, E0h for white */
};

static void push(struct psion_searcher *sr, struct gen *g, uint16_t v)
{
    g->list -= 2;
    set_ml16(sr, g->list, v);
}

static void add(struct psion_searcher *sr, struct gen *g, uint16_t info, uint16_t move)
{
    push(sr, g, info);
    push(sr, g, move);
}

/* A capture is generated unless it is one of the moves to leave out. A
 * quiet move is checked only against the first (as in Lang's code). */
static int wanted(struct psion_position *pos, struct gen *g, uint16_t move)
{
    return move != g->skip1 && move != SCRATCH(pos)->skip;
}

/* An en-passant capture by the pawn on s. */
static void en_passant(struct psion_searcher *sr, struct gen *g, int s)
{
    uint16_t to = (uint8_t)(ENTRY(sr, LAST_MOVE)->to + g->side);
    uint16_t move = (uint16_t)((((uint8_t)s) << 8 | to) + 1);
    if (wanted(PSION_POS(sr), g, move))
        add(sr, g, 0, move);
}

/* The four promotions of a pawn's move (from-square + 0, 1, 10h,
 * 11h), the first with 20h in the high byte of its info word. */
static void promotions(struct psion_searcher *sr, struct gen *g, uint16_t move, uint8_t captured)
{
    static const uint8_t step[4] = { 0x00, 0x01, 0x0F, 0x01 };
    uint16_t info = 0x2000 | captured;
    for (int i = 0; i < 4; i++) {
        move = (uint16_t)((uint8_t)((move >> 8) + step[i]) << 8 | (uint8_t)move);
        if (wanted(PSION_POS(sr), g, move))
            add(sr, g, info, move);
        info = 0;
    }
}

/* A sliding piece. dirs points at its direction steps, first the step itself,
 * then the differences to the next one, ending in 0. Each step is used in
 * both directions. */
static void slider(struct psion_searcher *sr, struct gen *g, int black, int n, uint16_t dirs, uint8_t step)
{
    int s = SQUARE_OF(sr, black, n);
    uint8_t fsq = (uint8_t)s;
    for (;;) {
        for (int back = 0; back < 2; back++) {
            int d = back ? -step : step;
            uint8_t piece;
            for (;;) {
                s += d;
                piece = CELL(sr, s).piece;
                if (piece != 0)
                    break;
                uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)s);
                if (move != g->skip1)
                    add(sr, g, g->side, move);
            }
            if (!BORDER(piece)) {
                piece ^= g->side;
                if (!(piece & 0x80)) {
                    uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)s) + 1);
                    if (wanted(PSION_POS(sr), g, move))
                        add(sr, g, g->side, move);
                }
            }
            /* Back to the piece's square. */
            s = fsq;
        }
        step = (uint8_t)(step + data_steps[++dirs]);
        if (step == 0)
            break;
    }
}

/* A knight. From the square 42h before it, the steps (ending in 0) lead to
 * its targets in turn. */
static void leaper(struct psion_searcher *sr, struct gen *g, int black, int n)
{
    int s = SQUARE_OF(sr, black, n);
    uint8_t fsq = (uint8_t)s;
    uint16_t dirs = DATA_KNIGHT_STEPS - 1;
    s -= 0x42;
    uint8_t piece = CELL(sr, s).piece;
    for (;;) {
        if (piece == 0) {
            uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)s);
            if (move != g->skip1)
                add(sr, g, g->side, move);
        } else if (!BORDER(piece)) {
            piece ^= g->side;
            if (!(piece & 0x80)) {
                uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)s) + 1);
                if (wanted(PSION_POS(sr), g, move))
                    add(sr, g, g->side, move);
            }
        }
        uint8_t d = data_steps[++dirs];
        if (d == 0)
            break;
        s += d;
        piece = CELL(sr, s).piece;
    }
}

/* The pawn's captures: one square to each side of the
 * square ahead, s. */
static void pawn_captures(struct psion_searcher *sr, struct gen *g, uint8_t fsq, int s)
{
    s += 2;
    for (int i = 0; i < 2; i++) {
        if (i == 1)
            s -= 4;
        uint8_t piece = CELL(sr, s).piece;
        if (piece == 0 || BORDER(piece))
            continue;
        piece ^= g->side;
        if (piece & 0x80)
            continue;
        uint16_t move = (uint16_t)((fsq << 8 | (uint8_t)s) + 1);
        if (wanted(PSION_POS(sr), g, move))
            add(sr, g, piece, move);
    }
}

/* The capture-promotions of a pawn whose way ahead is blocked on the seventh
 * rank. */
static void pawn_capture_promotions(struct psion_searcher *sr, struct gen *g, uint8_t fsq, int s)
{
    s += 2;
    for (int i = 0; i < 2; i++) {
        if (i == 1)
            s -= 4;
        uint8_t piece = CELL(sr, s).piece;
        if (piece == 0 || BORDER(piece))
            continue;
        piece ^= g->side;
        if (piece & 0x80)
            continue;
        promotions(sr, g, (uint16_t)((fsq << 8 | (uint8_t)s) + 1), piece);
    }
}

/* A pawn. `ahead` is its step (20h or -20h, from the side). On
 * the ranks where (from-square & C0h) has even parity, the second and
 * seventh, a pawn can make a double step or a promotion. */
static void pawn(struct psion_searcher *sr, struct gen *g, int black, int n)
{
    int s = SQUARE_OF(sr, black, n);
    uint8_t fsq = (uint8_t)s;
    int ahead = (int8_t)g->side;
    s += ahead;
    uint8_t piece = CELL(sr, s).piece;
    uint16_t move = (uint16_t)(fsq << 8 | (uint8_t)s);

    if (!EVEN(fsq & 0xC0)) {
        /* An ordinary step; a promotion if the target is on the last
         * rank (even parity of its C0h bits). */
        if (piece == 0 && move != g->skip1)
            add(sr, g, EVEN((uint8_t)s & 0xC0) ? 0x2000 : 0, move);
        pawn_captures(sr, g, fsq, s);
        return;
    }
    if (piece == 0) {
        int s2 = s + ahead;
        uint8_t piece2 = CELL(sr, s2).piece;
        if (piece2 == 0) {
            /* The step, and the double step (from-square + 1). */
            if (move != g->skip1)
                add(sr, g, 0, move);
            uint16_t dbl = (uint16_t)((uint8_t)(fsq + 1) << 8 | (uint8_t)s2);
            if (dbl != g->skip1)
                add(sr, g, 0, dbl);
            pawn_captures(sr, g, fsq, s);
        } else if (!BORDER(piece2)) {
            /* The square two ahead is taken: only the step. */
            if (move != g->skip1)
                add(sr, g, piece2, move);
            pawn_captures(sr, g, fsq, s);
        } else {
            /* The step reaches the last rank: the promotions, then the
             * capture-promotions. */
            promotions(sr, g, move, piece2);
            pawn_capture_promotions(sr, g, fsq, s);
        }
        return;
    }
    /* The square ahead is taken. */
    uint8_t beyond = CELL(sr, s + ahead).piece;
    if (beyond == 0 || !BORDER(beyond))
        pawn_captures(sr, g, fsq, s);
    else
        pawn_capture_promotions(sr, g, fsq, s);
}

/* The king, last in the list. Its steps to squares the opponent attacks are
 * left out. */
static void king(struct psion_searcher *sr, struct gen *g, int black, int n)
{
    int s = SQUARE_OF(sr, black, n);
    int opp = !black;                   /* the opponent's attack table */
    uint16_t move = (uint16_t)(((uint8_t)s) << 8);

    /* Castling: the king has not moved (bit 2) and is not in check. */
    if (!(CELL(sr, s).piece & PIECE_MOVED) && !(STATE(sr)->last.flags & ENTRY_CHECK)) {
        uint8_t pieces = CELL(sr, s + 2).piece | CELL(sr, s + 4).piece;
        if (pieces == 0 && (pieces = CELL(sr, s + 6).piece) != 0 && !(pieces & 0x04)
                && (att_word(PSION_POS(sr), opp, s + 2) | att_word(PSION_POS(sr), opp, s + 4)) == 0) {
            move = (uint16_t)(((move & 0xFF00) | (uint8_t)s) + 0x104);
            if (move != g->skip1)
                add(sr, g, 0, move);
            move = (uint16_t)(move - 0x100);
        }
        pieces = CELL(sr, s - 2).piece | CELL(sr, s - 4).piece | CELL(sr, s - 6).piece;
        if (pieces == 0 && (pieces = CELL(sr, s - 8).piece) != 0 && !(pieces & 0x04)
                && (att_word(PSION_POS(sr), opp, s - 2) | att_word(PSION_POS(sr), opp, s - 4)) == 0) {
            move = (uint16_t)(((move & 0xFF00) | (uint8_t)s) + 0xFC);
            if (move != g->skip1)
                add(sr, g, 0, move);
            move = (uint16_t)(move - 0x100);
        }
    }

    /* The king's steps: from the square 22h before it, the steps (ending in
     * 0). A target the opponent attacks is left out. */
    uint16_t dirs = DATA_KING_STEPS - 1;
    s -= 0x22;
    uint8_t step = 0;
    for (;;) {
        s += step;
        uint8_t p = CELL(sr, s).piece;
        if (p == 0) {
            if (att_word(PSION_POS(sr), opp, s) == 0) {
                move = (uint16_t)((move & 0xFF00) | (uint8_t)s);
                if (move != g->skip1)
                    add(sr, g, 0, move);
            }
        } else if (!BORDER(p) && !((p ^ g->side) & 0x80)) {
            if (att_word(PSION_POS(sr), opp, s) == 0) {
                move = (uint16_t)(((move & 0xFF00) | (uint8_t)s) + 1);
                if (wanted(PSION_POS(sr), g, move))
                    add(sr, g, 0, move);
            }
        }
        step = data_steps[++dirs];
        if (step == 0)
            break;
    }
}

/* Generate the moves, leaving out skip1 and skip2. Returns the top of the
 * list. */
static uint16_t generate(struct psion_searcher *sr, uint16_t skip1, uint16_t skip2)
{
    struct gen g;
    g.skip1 = skip1;
    SCRATCH(sr)->skip = skip2;

    /* The ply's base. */
    uint16_t base = LIST_BASE(sr, PLY2(sr));
    g.list = base;

    /* The side to move, and its piece list. */
    int black = (PSTATE(sr)->side & 0x80) != 0;
    /* The first slot in use. */
    int n = POSV(sr)->first[black];
    g.side = black ? 0x20 : 0xE0;

    /* En passant, if the last move was a double step and exactly one of bits
     * 6 and 7 of its target is set: the pawns to each side of its target. */
    if (ENTRY(sr, LAST_MOVE)->from & 1) {
        uint8_t last = ENTRY(sr, LAST_MOVE)->to;
        if (!EVEN(last & 0xC0)) {
            int s = (uint8_t)(0x02 + last);
            for (int i = 0; i < 2; i++) {
                if (i == 1)
                    s -= 4;
                uint8_t p = CELL(sr, s).piece;
                if (p == 0 || BORDER(p) || !((p ^ g.side) & 0x80)
                        || !is_pawn(p))
                    continue;
                en_passant(sr, &g, s);
            }
        }
    }

    /* The pieces, in the order of the piece list. */
    for (;; n++) {
        if (n == 16) {
            /* The side's king has been captured (see psion_engine/evaluate.c):
             * its handler, which ends the list, is gone, and Lang's walk
             * runs past the table (into the squares' words). The list
             * ends here, without king moves. */
            host_notice_once(sr, NOTICE_KING, "a king was captured in the search (Psion 2.13 allows "
                        "a king next to the other king); scored as lost for its side");
            break;
        }
        uint16_t handler = PIECES(sr, black)->gen[n];
        switch (handler) {
        case GEN_NOTHING:            /* an empty slot (a captured piece) */
            continue;
        case GEN_QUEEN:
            slider(sr, &g, black, n, DATA_QUEEN_STEPS, 0x1E);
            continue;
        case GEN_ROOK:
            slider(sr, &g, black, n, DATA_ROOK_STEPS, 0x20);
            continue;
        case GEN_BISHOP:
            slider(sr, &g, black, n, DATA_BISHOP_STEPS, 0x1E);
            continue;
        case GEN_KNIGHT:
            leaper(sr, &g, black, n);
            continue;
        case GEN_PAWN:
            pawn(sr, &g, black, n);
            continue;
        case GEN_BLACK_KING:
        case GEN_WHITE_KING:
            if ((handler == GEN_BLACK_KING) != black)
                searcher_fault(sr, "move generator: the other side's king");
            king(sr, &g, black, n);
            break;
        default:
            searcher_fault(sr, "move generator: unknown handler");
            continue;
        }
        break;
    }

    /* The end of the list (two words of 0), and where the next ply's list
     * starts. */
    push(sr, &g, 0);
    push(sr, &g, 0);
    uint16_t end = g.list;
    /* Past Lang's buffer Psion would overwrite the game's history (bug 3)
     * or, for the user's list, its far end (bug 4): a notice when strict. */
    if (end >= USER_LISTS_START) {
        if (end < LANG_USER_LIST_END)
            host_notice_once(sr, NOTICE_USER_LIST,
                             "the user's move list passed Lang's 76 entries (Psion 2.13 "
                             "would run into the history's far end)");
    } else if (end < LANG_LISTS_END) {
        host_notice_once(sr, NOTICE_SEARCH_LISTS,
                         "the search's move lists passed Lang's buffer (Psion 2.13 "
                         "would overwrite the game's moves)");
    }
    int next = PLY2(sr) + 2;                /* the next ply's base */
    LIST_BASE(sr, next) = end;
    uint16_t list = LIST_BASE(sr, next - 2);
    set_ml16(sr, list + 2, 0);
    return list;
}

uint16_t gen_moves_except(struct psion_searcher *sr, uint16_t skip1, uint16_t skip2)
{
    return generate(sr, skip1, skip2);
}
