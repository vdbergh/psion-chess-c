/* Richard Lang's evaluation (Psion Chess 2.13): its last part, after the
 * pieces' handlers.
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * 1. King safety: whether the king of the side that has just moved is
 * attacked, using the attack tables the handlers built.
 * 2. The pinned pieces the sliders found. A pinned piece's attacks, except
 * along the pin, are taken out of its side's attack table.
 * 3. The pawn structure, with the pawns on the seventh rank, from the masks
 * per file and the file tables. The result is kept until the pawns change.
 * 4. The exchanges: for each piece of each side, what it can lose on its
 * square, from both sides' attack tables (which are cleared on the way).
 * The two largest threats of each side are kept, and where the largest is.
 * 5. The score, with flags for the move written into its move-list entry.
 */
#include "psion_engine.h"
#include "board.h"
#include "eval.h"
#include "vars_searcher.h"

/* Whether a byte has even parity, as Lang's code tests it. The board's border
 * squares have even parity, pieces odd. */
#define EVEN(x) (psion_parity((uint8_t)(x)))

/* --- 2. The work list --------------------------------------------- */

/* A pinned piece's attacks, except along its pin, come off its side's
 * sliders' table (RAYS): the weight is subtracted, as a word, at each square
 * it attacks. */

static void unpin_hit(struct psion_position *pos, int sq, int black, uint16_t weight)
{
    struct ray *r = &RAYS(pos, black, sq);
    uint16_t w = (uint16_t)((r->first | r->xray << 8) - weight);
    r->first = (uint8_t)w;
    r->xray = (uint8_t)(w >> 8);
}

/* A pinned slider. Its steps: the first as a word, the others as bytes,
 * ending in 0; along each, both ways, the first square that is not empty. A
 * step equal to the pin's (either sign) is skipped. The board's bytes are
 * or'ed into the step's high byte, so a first step stored as a negative word
 * stops after one square. */
static void unpin_slider(struct psion_position *pos, int at, int black, uint16_t steps,
                         uint16_t weight, uint8_t pin)
{
    if (pin & 0x80)
        pin = (uint8_t)-pin;
    uint16_t step = data_word(data_steps, steps);
    steps = (uint16_t)(steps + 2);
    int sq = at;
    /* Back to the piece's square, in the board page of the square before
     * (Lang's (sq - step) & FF00h | at's low byte). */
    for (;;) {
        if ((uint8_t)step != pin) {
            uint8_t hit;
            do {
                sq = square_add(sq, step);
                hit = (uint8_t)((step >> 8) | board_byte(pos, sq));
                step = (uint16_t)((step & 0xFF) | hit << 8);
            } while (hit == 0);
            if (!EVEN(hit))
                unpin_hit(pos, sq, black, weight);
            step = (uint16_t)(int16_t)(int8_t)step;
            sq = (((BOARD_AT + square_add(sq, (uint16_t)-step)) & 0xFF00) | (at & 0xFF)) - BOARD_AT;
            do {
                sq = square_add(sq, (uint16_t)-step);
                hit = (uint8_t)((step >> 8) | board_byte(pos, sq));
                step = (uint16_t)((step & 0xFF) | hit << 8);
            } while (hit == 0);
            if (!EVEN(hit))
                unpin_hit(pos, sq, black, weight);
            step = (uint16_t)(int16_t)(int8_t)step;
            sq = (((BOARD_AT + square_add(sq, step)) & 0xFF00) | (at & 0xFF)) - BOARD_AT;
        }
        uint8_t next = data_steps[steps];
        steps = (uint16_t)(steps + 1);
        step = (uint16_t)((step & 0xFF00) | next);
        if (next == 0)
            return;
    }
}

/* A pinned knight: the squares of its steps (bytes, from 42h before
 * it, ending in 0). */
static void unpin_knight(struct psion_position *pos, int at, int black, uint16_t steps, uint16_t weight)
{
    int sq = at - 0x42;
    for (;;) {
        uint8_t hit = board_byte(pos, sq);
        if (hit != 0 && !EVEN(hit))
            unpin_hit(pos, sq, black, weight);
        uint8_t step = data_steps[steps];
        steps = (uint16_t)(steps + 1);
        if (step == 0)
            return;
        sq += step;
    }
}

/* A pinned pawn: its two captures (the steps s and s + 4; s is the
 * word in the piece's row itself), except one along the pin (either
 * sign). */
static void unpin_pawn(struct psion_position *pos, int at, int black, uint16_t step,
                       uint16_t weight, uint8_t pin)
{
    int sq = square_add(at, step);
    uint8_t s = (uint8_t)step;
    if (s != pin && s != (uint8_t)-pin) {
        uint8_t hit = board_byte(pos, sq);
        if (hit != 0 && !EVEN(hit))
            unpin_hit(pos, sq, black, weight);
        s = (uint8_t)(s + 4);
        if (s == (uint8_t)-pin || s == pin)
            return;
    }
    sq += 4;
    uint8_t hit = board_byte(pos, sq);
    if (hit != 0 && !EVEN(hit))
        unpin_hit(pos, sq, black, weight);
}

/* The pinned pieces the sliders found, the last first: a square (high byte)
 * and the pin's step (low). If the same square comes again further down, the
 * item is dropped and the other gets step 1. Each piece's row in the pins'
 * table (by its type) gives its attack table, its steps, its handler and the
 * weight of an attack. */
static void work_list(struct psion_position *pos, struct eval *e)
{
    while (e->nitems > 0) {
        uint16_t item = e->items[--e->nitems];
        int dup = 0;
        for (int k = e->nitems - 1; k >= 0; k--) {
            if ((e->items[k] >> 8) == (item >> 8)) {
                e->items[k] = (uint16_t)((e->items[k] & 0xFF00) | 1);
                dup = 1;
                break;
            }
        }
        if (!dup) {
            int at = item >> 8;
            uint8_t pin = (uint8_t)item;
            uint16_t row = (uint16_t)((CELL(pos, at).piece & PIECE_KIND) + DATA_PINS);
            uint16_t table = data_word(data_pieces, row), steps = data_word(data_pieces, row + 2u);
            uint16_t handler = data_word(data_pieces, row + 4u);
            uint16_t weight = data_word(data_pieces, row + 6u);
            if (table != PIN_WHITE_RAYS && table != PIN_BLACK_RAYS)
                position_fault(pos, "evaluation: not a sliders' table");
            int black = table == PIN_BLACK_RAYS;
            switch (handler) {
            case PIN_SLIDER:
                unpin_slider(pos, at, black, steps, weight, pin);
                break;
            case PIN_KNIGHT:
                unpin_knight(pos, at, black, steps, weight);
                break;
            case PIN_PAWN:
                unpin_pawn(pos, at, black, steps, weight, pin);
                break;
            default:
                position_fault(pos, "evaluation: unknown item handler");
            }
        }
    }
}

/* --- 1. King safety ----------------------------------------------- */

/* Whether a piece of a side's list (from its head) attacks the square sq.
 * Returns 1 and the attacker's square. */
static int attacked_by(struct psion_position *pos, int black, int sq, uint8_t *square)
{
    struct walk w;
    w.code = 0;
    int found = attacked_by_list(pos, black, POSV(pos)->head[black], (uint16_t)sq, &w);
    if (found)
        *square = w.square;
    return found;
}

/* The king of the side that has just moved: the score (for the side to move:
 * halved by the phase's shift first) gets 2 less if the king is attacked at
 * all, and 8 more against it if by more than the sliders' x-rays (the bits
 * 15h of the count) or by more than one piece; else the scratch's mark notes
 * the check and the checking piece's slot. */
static uint16_t king_safety(struct psion_searcher *sr, uint16_t score)
{
    uint8_t side = PSTATE(sr)->side;
    score = (uint16_t)((int16_t)score >> (side & 3));
    int white_to_move = !(side & 0x80);
    /* The other side's king, and the side to move's attacks on it: all
     * of them (ATTACKS, the even byte) and the direct ones (RAYS, the
     * first piece met). */
    int king = SQUARE_OF(sr, white_to_move, 15);
    int mover = !white_to_move;
    uint8_t direct = RAYS(sr, mover, king).first;
    uint8_t all = (uint8_t)(ATTACKS(sr, mover, king).near + direct);
    int sgn = white_to_move ? 1 : -1;
    if (all == 0)
        return score;
    score = (uint16_t)(score + 2 * sgn);
    if (direct == 0) {
        SCRATCH(sr)->marks = 0x80;
        return score;
    }
    if (EVEN(direct & 0x15) || (uint8_t)(direct - all) != 0) {
        score = (uint16_t)(score + 8 * sgn);
        SCRATCH(sr)->mark = 0x01;
        SCRATCH(sr)->marks = 0x90;
        return score;
    }
    uint8_t attacker = 0;       /* a direct attack: there is an attacker */
    attacked_by(PSION_POS(sr), white_to_move ? 0 : 1, king, &attacker);
    SCRATCH(sr)->mark = attacker;
    SCRATCH(sr)->marks = 0x80;
    return score;
}

/* --- 3. The pawn structure ---------------------------------------- */

/* The side's pawns on the seventh rank, mask: one bit per file, from h (bit
 * 7) down. For each, the square ahead (sq, walking from h8 or h1 down two
 * bytes a file; it does not move on for a set bit right after one just
 * handled):
 * - empty, the side to move's opponent's pawn: 6 (or 6 + 32 if the square is
 *   not attacked, with the pawn taken off) if one of the side's pieces can
 *   stop it, else 72 if the square is safe;
 * - empty, the side to move's own pawn: 72 if it can promote safely;
 * - occupied: 72 on conditions of the attack tables.
 * All against the side, or for it (sgn). */
static uint16_t seventh_rank(struct psion_position *pos, uint16_t score, uint8_t mask,
                             int black, uint8_t side)
{
    if (mask == 0)
        return score;
    int sq = black ? 0x0E : 0xEE;
    int sgn = black ? 1 : -1;
    int own = black, opp = !black;      /* whose attack tables */
    int to_move = black ? !(side & 0x80) : (side & 0x80) != 0;
    for (;;) {
        while (!(mask & 0x80)) {
            sq -= 2;
            mask = (uint8_t)(mask + mask);
        }
        if (CELL(pos, sq).piece == 0) {
            /* Can one of the side's pieces stop it: the first slot of the
             * side's list on the board (a captured piece's square has bits
             * 11h), with a value, and below 10h? */
            const struct pieces *list = PIECES(pos, black);
            int n = POSV(pos)->first[black];
            uint8_t v;
            for (;; n++) {
                if (n > 15)
                    position_fault(pos, "evaluation: past the piece list");
                if (list->at[n] & 0x11)
                    continue;
                v = (uint8_t)list->flags[n];
                if (v == 0)
                    break;
                v = (uint8_t)(v - 0x10);
                if (!(v & 0x80))
                    break;
            }
            if (!to_move) {
                if (v != 0) {
                    score = (uint16_t)(score + sgn * 6);
                    if (att_word(pos, own, sq) == 0) {
                        /* The square ahead safe, with the pawn off its
                         * square? */
                        int behind = sq + (black ? 0x20 : -0x20);
                        uint16_t pawn = cell_word(pos, behind);
                        set_cell(pos, behind, 0);
                        uint8_t attacker;
                        int attacked = attacked_by(pos, black, sq, &attacker);
                        set_cell(pos, behind, pawn);
                        if (!attacked)
                            score = (uint16_t)(score + sgn * 0x20);
                    }
                } else if (ATTACKS(pos, own, sq).steps == 0 ||
                           ATTACKS(pos, opp, sq).steps != 0) {
                    score = (uint16_t)(score + sgn * 0x48);
                }
            } else {
                SCRATCH(pos)->marks |= 0x18;
                if (v == 0) {
                    if (ATTACKS(pos, opp, sq).steps != 0) {
                        score = (uint16_t)(score + sgn * 0x48);
                    } else {
                        uint8_t a = black
                            ? (uint8_t)(ATTACKS(pos, 1, sq + 0x1E).steps | ATTACKS(pos, 1, sq).steps | ATTACKS(pos, 1, sq + 0x22).steps)
                            : (uint8_t)(ATTACKS(pos, 0, sq - 0x1E).steps | ATTACKS(pos, 0, sq).steps | ATTACKS(pos, 0, sq - 0x22).steps);
                        if (a == 0)
                            score = (uint16_t)(score + sgn * 0x48);
                    }
                }
            }
        }
        mask = (uint8_t)(mask + mask);
        if (mask == 0)
            return score;
    }
}

/* The pawn structure, from the masks per file (for each of the 5 groups, the
 * sides' pawns), through the file tables. The result is kept while the pawns
 * do not change (last_file clear); the score gets it, and the material
 * balance. */
static uint16_t pawn_structure(struct psion_searcher *sr, uint16_t score)
{
    uint8_t side = PSTATE(sr)->side;
    if (side & 0x80)
        SCRATCH(sr)->mark |= 0x10;
    uint16_t kept = (uint16_t)(POSV(sr)->pawn_score | POSV(sr)->last_file << 8);
    uint8_t value = (uint8_t)kept;
    if ((kept >> 8) != 0) {
        uint8_t lo_mask, hi_mask;
        if (side & 0x40) {
            /* The pawns on the seventh rank: black's, white's. */
            const uint8_t *files = POSV(sr)->pawn_files;
            uint8_t black7 = files[2], white7 = files[0x0D];
            if (black7 | white7) {
                score = seventh_rank(PSION_POS(sr), score, white7, 0, side);
                score = seventh_rank(PSION_POS(sr), score, black7, 1, side);
            } else {
                POSV(sr)->last_file = 0;
            }
            /* The isolated pawns, by the table of the files away from any
             * pawn: for each group, a pawn's file against its neighbours'. */
            int p = 3;
            uint8_t a = files[p++];
            uint8_t acc_and = a, acc_or = a, isol = 0xFF, both = black7;
            lo_mask = black7;
            for (int i = 0; i < 5; i++) {
                isol &= eval8(sr, (uint16_t)(FILES_AWAY + a));
                a = files[p];
                lo_mask |= a;
                acc_and &= eval8(sr, (uint16_t)(FILES_AWAY + a));
                both |= (uint8_t)(files[p++] & isol);
                a = files[p++];
                acc_and |= a;
                acc_or |= a;
            }
            value = (uint8_t)(eval8(sr, (uint16_t)(FILES_PASSED + both)) - eval8(sr, (uint16_t)(FILES_PASSED + acc_and)));
            hi_mask = acc_or;
        } else {
            /* No pawn can promote soon: the masks or'ed. */
            const uint8_t *files = POSV(sr)->pawn_files;
            uint16_t m = 0;
            for (int k = 2; k < 0x0E; k += 2)
                m |= (uint16_t)(files[k] | files[k + 1] << 8);
            lo_mask = (uint8_t)m;
            hi_mask = (uint8_t)(m >> 8);
            value = 0;
        }

        value = (uint8_t)(value + eval8(sr, (uint16_t)(FILES_WHITE + lo_mask)) - eval8(sr, (uint16_t)(FILES_BLACK + hi_mask)));
        POSV(sr)->pawn_score = value;
    }
    score = (uint16_t)(score + (int16_t)(int8_t)value);
    return (uint16_t)(score + POSV(sr)->balance);
}

/* --- 4. The exchanges --------------------------------------------- */

/* What the piece (worth value) can lose on its square, from the attackers
 * (the opponent's; low byte: the first wave, high: the second) and the
 * defenders (its own, the same). An attack count indexes the tables of the
 * exchanges: the value of the least piece among them, and the count without
 * it. Each recapture costs the score 1, an undefended piece the phase.
 * Returns 1 with the threat (what the piece loses), or 0 if it loses nothing. */
static int exchange(struct psion_searcher *sr, uint8_t value, uint16_t attackers, uint16_t defenders,
                    uint16_t *score, uint8_t *threat)
{
    uint8_t att = (uint8_t)attackers, att2 = (uint8_t)(attackers >> 8);
    uint8_t def = (uint8_t)defenders, def2 = (uint8_t)(defenders >> 8);
    /* What the piece's side has lost so far, and the bounds of what it
     * loses in the end (signed bytes). */
    uint8_t loss = value, most = value, least = 0xFF;
    if ((def & 0xC0) == 0)
        *score = (uint16_t)(*score - VARS(sr)->phase);
    if (def == 0) {
        def = def2;
        def2 = 0;
        *score = (uint16_t)(*score - 1);
    }
    /* The least attacker takes, and may be taken back. */
    loss = (uint8_t)(loss - eval8(sr, (uint16_t)(LEAST_VALUE + att)));
    if (!(loss & 0x80))
        least = loss;
    for (;;) {
        att = eval8(sr, (uint16_t)(LEAST_OFF + att));
        if (att == 0) {
            att = att2;
            att2 = 0;
            if (att == 0)
                break;                  /* no attacker left */
        }
        *score = (uint16_t)(*score - 1);
        /* The least defender takes back, and is taken. */
        loss = (uint8_t)(loss + eval8(sr, (uint16_t)(LEAST_VALUE + def)));
        if ((uint8_t)(loss - most) & 0x80) {
            if ((uint8_t)(loss - least) & 0x80)
                break;
            most = loss;
        }
        def = eval8(sr, (uint16_t)(LEAST_OFF + def));
        if (def == 0) {
            def = def2;
            def2 = 0;
            if (def == 0) {
                *threat = most;         /* no defender left */
                return 1;
            }
            *score = (uint16_t)(*score - 1);
        }
        /* The next attacker is taken back. */
        loss = (uint8_t)(loss - eval8(sr, (uint16_t)(LEAST_VALUE + att)));
        if ((uint8_t)(loss - least) & 0x80)
            continue;
        if (!((uint8_t)(loss - most) & 0x80)) {
            *threat = most;
            return 1;
        }
        least = loss;
    }
    *threat = least;
    return !(least & 0x80);
}

/* Keep the threat among the two largest of the side (mine: the side to
 * move's, theirs: the other's; and the square of the largest of mine). A
 * threat to the piece that gives check (mark) counts 2 more. */
static void record_threat(struct psion_position *pos, uint8_t threat, uint8_t sq)
{
    uint8_t flags = SCRATCH(pos)->mark;
    if (!(flags & 0x10)) {
        if (flags == sq) {
            threat = (uint8_t)(threat + 2);
            SCRATCH(pos)->marks |= 0x40;
        }
        uint8_t first = SCRATCH(pos)->mine[0];
        if (threat >= first) {
            SCRATCH(pos)->mine[0] = threat;
            SCRATCH(pos)->mine[1] = first;
            SCRATCH(pos)->threat_sq = sq;
        } else if (threat > SCRATCH(pos)->mine[1]) {
            SCRATCH(pos)->mine[1] = threat;
        }
    } else {
        uint8_t first = SCRATCH(pos)->theirs[0];
        if (threat > first) {
            SCRATCH(pos)->theirs[0] = threat;
            SCRATCH(pos)->theirs[1] = first;
        } else if (threat > SCRATCH(pos)->theirs[1]) {
            SCRATCH(pos)->theirs[1] = threat;
        }
    }
}

/* A square's word in the sliders' table (RAYS), and cleared. */
static uint16_t take_rays(struct psion_position *pos, int black, int sq)
{
    struct ray *r = &RAYS(pos, black, sq);
    uint16_t w = (uint16_t)(r->first | r->xray << 8);
    r->first = r->xray = 0;
    return w;
}

/* The side's pieces, from its first slot to the first attacked one without a
 * value (the low byte of its flags: the king's): for each attacked piece,
 * what it can lose. Both sides' sliders' tables (RAYS: the first wave) are
 * cleared on the way; the attack tables (ATTACKS) are the second wave. A
 * captured piece's square is CAPTURED, whose RAYS are between the guards and
 * the sliders' table. */
static uint16_t exchanges(struct psion_searcher *sr, uint16_t score, int black)
{
    const struct pieces *list = PIECES(sr, black);
    for (int n = POSV(sr)->first[black];; n++) {
        if (n > 15)
            searcher_fault(sr, "evaluation: past the piece list");
        int sq = SQUARE_OF(sr, black, n);
        uint16_t att = take_rays(PSION_POS(sr), !black, sq);
        att = (uint16_t)(att + att_word(PSION_POS(sr), !black, sq));
        if (att != 0 && (att & 0xFF) == 0)
            att = (uint16_t)((att >> 8) & 0xC0);    /* only the second wave */
        if (att == 0) {
            take_rays(PSION_POS(sr), black, sq);
            continue;
        }
        uint8_t value = (uint8_t)list->flags[n];
        if (value == 0)
            return score;
        uint16_t def = take_rays(PSION_POS(sr), black, sq);
        def = (uint16_t)(def + att_word(PSION_POS(sr), black, sq));
        uint8_t threat = value;
        if (def == 0 || exchange(sr, value, att, def, &score, &threat))
            record_threat(PSION_POS(sr), threat, (uint8_t)sq);
    }
}

/* --- 5. The score ------------------------------------------------- */

/* The score for the side to move, from the score so far, less twice the
 * largest threat to the side to move and once the second, plus the opponent's
 * threats' share; and the flags for the move in its entry in the move list.
 * The results are in struct eval. */
static void score(struct psion_searcher *sr, struct eval *e, uint16_t total)
{
    const uint8_t *mine = SCRATCH(sr)->mine, *theirs = SCRATCH(sr)->theirs;
    uint16_t flags = (uint16_t)(SCRATCH(sr)->mark | SCRATCH(sr)->marks << 8);
    if (flags & 0x10) {
        flags = (uint16_t)(flags & 0xFFEF);
        total = (uint16_t)-total;
    }
    uint16_t before = total;
    uint16_t entry_flags = (flags & 0x8000) ? flags
                         : (uint16_t)((flags & 0xFF00) | SCRATCH(sr)->threat_sq);
    if (mine[0] != 0) {
        /* The side to move's largest threat counts twice, the second once. */
        total = (uint16_t)(total - 2 * mine[0] - mine[1]);
        entry_flags |= 0x10;
    }
    uint16_t threats = (uint16_t)(total + 2 * theirs[0]);
    if (theirs[0] != 0) {
        int again = 0;                  /* 2000h stays */
        entry_flags |= 0x3000;
        if (mine[0] == 0 && (flags & 0x8000))
            total = (uint16_t)(total + 1);
        if (mine[0] == 0 || !(flags & 0x4000)) {
            total = (uint16_t)(total + 2);
            if (theirs[1] != 0) {
                total = (uint16_t)(total + 3);
                if (!((uint8_t)(theirs[1] - 0x10) & 0x80))
                    total = (uint16_t)(total + 2);
                again = (STATE(sr)->last.flags & 0xB0) != 0;
            }
        }
        if (!again && (STATE(sr)->last.target & 0x10))
            entry_flags &= 0xDFFF;
    }
    e->score = total;
    e->threats = threats;
    e->before = before;
    ENTRY(sr, e->entry)->target = (uint8_t)entry_flags;
    ENTRY(sr, e->entry)->flags |= (uint8_t)(entry_flags >> 8);
    e->bound_p2 = (uint16_t)(PLY2(sr) + 2);
    e->bound = BOUND(sr, PLY2(sr));
}

/* The black king's handler, which finishes the evaluation. */
void eval_finish(struct psion_searcher *sr, struct eval *e)
{
    uint16_t score_so_far = king_safety(sr, e->score);
    work_list(PSION_POS(sr), e);
    score_so_far = pawn_structure(sr, score_so_far);
    score_so_far = exchanges(sr, score_so_far, 0);
    /* The other side. */
    SCRATCH(sr)->mark ^= 0x10;
    score_so_far = exchanges(sr, (uint16_t)-score_so_far, 1);
    score(sr, e, score_so_far);
}
