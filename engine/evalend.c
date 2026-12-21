/* Richard Lang's evaluation, its last part (Psion Chess 2.13,
 * 0259:2993..2A3B..2CDD, 2CDE..2E2D), rewritten by hand from the lifted
 * code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The evaluation (2974) runs the pieces' handlers in the order of the
 * piece lists (docs/porting/stack.md, pattern 2). The black king's handler, at
 * 2A3B, comes last and finishes the evaluation (pattern 5):
 *
 * 1. King safety (2A3B..2A85, 2CDE..2D11): whether the king of the side
 *    that has just moved is attacked, using the attack tables the
 *    handlers built.
 * 2. The work list (2A85..2A39, items handled by 2993, 29C4, 29DF): the
 *    pinned pieces the sliders found. A pinned piece's attacks, except
 *    along the pin, are taken out of its side's attack table.
 * 3. The pawn structure (2A8A..2B0A, with the pawns on the seventh rank
 *    at 2D13..2E1D), from the masks per file at 5A52 and the tables at
 *    6A00..6D00. The result is kept at 5A60.
 * 4. The exchanges (2B1E..2C48): for each piece of each side, what it
 *    can lose on its square, from both sides' attack tables (which are
 *    cleared on the way). The two largest threats of each side are kept
 *    at 702..705, and where the largest is at 706.
 * 5. The score (2C4A..2CDD), returned in BP, with flags for the move
 *    written into its move-list entry.
 *
 * Readable C: the sections pass the score and their results as values.
 * The memory, and the results (struct eval, named after the registers
 * Lang's code leaves them in: see score()), are those of Lang's code.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* PF after an operation with this 8-bit result: set if even parity. The
 * board's border squares have even parity, pieces odd. */
#define EVEN(x) (psion_parity[(uint8_t)(x)])

/* --- 2. The work list --------------------------------------------- */

/* A pinned piece's attacks, except along its pin, come off its side's
 * sliders' table (RAYS: Lang's table at 180h or 190h from the board, in
 * the row of the table at 077E): the weight is subtracted, as a word, at
 * each square it attacks. */

static void unpin_hit(struct psion_position *eng, int sq, int black, uint16_t weight)
{
    struct ray *r = &RAYS(eng, black, sq);
    uint16_t w = (uint16_t)((r->first | r->xray << 8) - weight);
    r->first = (uint8_t)w;
    r->xray = (uint8_t)(w >> 8);
}

/* 2993: a pinned slider. Its steps: the first as a word, the others as
 * bytes, ending in 0; along each, both ways, the first square that is not
 * empty. A step equal to the pin's (either sign) is skipped. Lang's code
 * walks with the step in AL and ORs the board's bytes into AH, so a first
 * step stored as a negative word stops after one square. */
static void unpin_slider(struct psion_position *eng, int at, int black, uint16_t steps,
                         uint16_t weight, uint8_t pin)
{
    if (pin & 0x80)
        pin = (uint8_t)-pin;
    uint16_t step = data16(steps);
    steps = (uint16_t)(steps + 2);
    int sq = at;
    /* Back to the piece's square, in the board page of the square before
     * (Lang's (sq - step) & FF00h | at's low byte). */
    for (;;) {
        if ((uint8_t)step != pin) {
            uint8_t hit;
            do {
                sq = square_add(sq, step);
                hit = (uint8_t)((step >> 8) | board_byte(eng, sq));
                step = (uint16_t)((step & 0xFF) | hit << 8);
            } while (hit == 0);
            if (!EVEN(hit))
                unpin_hit(eng, sq, black, weight);
            step = (uint16_t)(int16_t)(int8_t)step;
            sq = (((BOARD_AT + square_add(sq, (uint16_t)-step)) & 0xFF00) | (at & 0xFF)) - BOARD_AT;
            do {
                sq = square_add(sq, (uint16_t)-step);
                hit = (uint8_t)((step >> 8) | board_byte(eng, sq));
                step = (uint16_t)((step & 0xFF) | hit << 8);
            } while (hit == 0);
            if (!EVEN(hit))
                unpin_hit(eng, sq, black, weight);
            step = (uint16_t)(int16_t)(int8_t)step;
            sq = (((BOARD_AT + square_add(sq, step)) & 0xFF00) | (at & 0xFF)) - BOARD_AT;
        }
        uint8_t next = data8(steps);
        steps = (uint16_t)(steps + 1);
        step = (uint16_t)((step & 0xFF00) | next);
        if (next == 0)
            return;
    }
}

/* 29C4: a pinned knight: the squares of its steps (bytes, from 42h before
 * it, ending in 0). */
static void unpin_knight(struct psion_position *eng, int at, int black, uint16_t steps, uint16_t weight)
{
    int sq = at - 0x42;
    for (;;) {
        uint8_t hit = board_byte(eng, sq);
        if (hit != 0 && !EVEN(hit))
            unpin_hit(eng, sq, black, weight);
        uint8_t step = data8(steps);
        steps = (uint16_t)(steps + 1);
        if (step == 0)
            return;
        sq += step;
    }
}

/* 29DF: a pinned pawn: its two captures (the steps s and s + 4; s is the
 * word in the piece's row itself), except one along the pin (either
 * sign). */
static void unpin_pawn(struct psion_position *eng, int at, int black, uint16_t step,
                       uint16_t weight, uint8_t pin)
{
    int sq = square_add(at, step);
    uint8_t s = (uint8_t)step;
    if (s != pin && s != (uint8_t)-pin) {
        uint8_t hit = board_byte(eng, sq);
        if (hit != 0 && !EVEN(hit))
            unpin_hit(eng, sq, black, weight);
        s = (uint8_t)(s + 4);
        if (s == (uint8_t)-pin || s == pin)
            return;
    }
    sq += 4;
    uint8_t hit = board_byte(eng, sq);
    if (hit != 0 && !EVEN(hit))
        unpin_hit(eng, sq, black, weight);
}

/* 2A27..2A39, 2A11: the pinned pieces the sliders found, pushed on the
 * stack down to the zero that 2974 pushed: a square (high byte) and the
 * pin's step (low). If the same square comes again further down, the item
 * is dropped and the other gets step 1. Each piece's row in the table at
 * 077E (by its type) gives its attack table, its steps, its handler and
 * the weight of an attack. */
static void work_list(struct psion_position *eng, struct eval *e)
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
            uint16_t row = (uint16_t)((CELL(eng, at).piece & 0xB8) + 0x077E);
            uint16_t table = data16(row), steps = data16((uint16_t)(row + 2));
            uint16_t handler = data16((uint16_t)(row + 4));
            uint16_t weight = data16((uint16_t)(row + 6));
            if (table != 0x180 && table != 0x190)
                psion_fault(table, "evaluation: not a sliders' table");
            int black = table == 0x190;
            switch (handler) {
            case 0x2993:
                unpin_slider(eng, at, black, steps, weight, pin);
                break;
            case 0x29C4:
                unpin_knight(eng, at, black, steps, weight);
                break;
            case 0x29DF:
                unpin_pawn(eng, at, black, steps, weight, pin);
                break;
            default:
                psion_fault(handler, "evaluation: unknown item handler");
            }
        }
    }
}

/* --- 1. King safety ----------------------------------------------- */

/* Whether a piece of a side's list (from its head, 5A48 or 5A4A)
 * attacks the square sq: 1B69. Returns 1 and the attacker's slot (low
 * byte). */
static int attacked_by(struct psion_position *eng, int black, int sq, uint8_t *slot)
{
    struct walk w;
    w.cx = 0;
    int found = attacked_by_list(eng, black, POSV(eng)->head[black], (uint16_t)sq, &w);
    if (found)
        *slot = w.slot;
    return found;
}

/* The king of the side that has just moved: the score (for the side to
 * move: halved by the phase's shift first) gets 2 less if the king is
 * attacked at all, and 8 more against it if by more than the sliders'
 * x-rays (the bits 15h of the count) or by more than one piece; else
 * 0708 notes the check and the checking piece's slot. */
static uint16_t king_safety(struct psion_searcher *eng, uint16_t score)
{
    uint8_t side = PSTATE(eng)->side;
    score = (uint16_t)((int16_t)score >> (side & 3));
    int white_to_move = !(side & 0x80);
    /* The other side's king, and the side to move's attacks on it: all
     * of them (ATTACKS, the even byte) and the direct ones (RAYS, the
     * first piece met). */
    int king = SQUARE_OF(eng, white_to_move, 15);
    int mover = !white_to_move;
    uint8_t direct = RAYS(eng, mover, king).first;
    uint8_t all = (uint8_t)(ATTACKS(eng, mover, king).near + direct);
    int sgn = white_to_move ? 1 : -1;
    if (all == 0)
        return score;
    score = (uint16_t)(score + 2 * sgn);
    if (direct == 0) {
        SCRATCH(eng)->marks = 0x80;
        return score;
    }
    if (EVEN(direct & 0x15) || (uint8_t)(direct - all) != 0) {
        score = (uint16_t)(score + 8 * sgn);
        SCRATCH(eng)->mark = 0x01;
        SCRATCH(eng)->marks = 0x90;
        return score;
    }
    uint8_t slot = 0;           /* a direct attack: there is an attacker */
    attacked_by(PSION_POS(eng), white_to_move ? 0 : 1, king, &slot);
    SCRATCH(eng)->mark = slot;
    SCRATCH(eng)->marks = 0x80;
    return score;
}

/* --- 3. The pawn structure ---------------------------------------- */

/* 2D13..2D94 (white) and 2D96..2E18 (black): the side's pawns on the
 * seventh rank, mask: one bit per file, from h (bit 7) down. For each,
 * the square ahead (sq, walking from h8 or h1 down two bytes a file; Lang's
 * code does not move on for a set bit right after one just handled):
 * - empty, the side to move's opponent's pawn: 6 (or 6 + 32 if the square
 *   is not attacked, by 1B69 with the pawn taken off) if one of the side's
 *   pieces can stop it, else 72 if the square is safe;
 * - empty, the side to move's own pawn: 72 if it can promote safely;
 * - occupied: 72 on conditions of the attack tables.
 * All against the side, or for it (sgn). */
static uint16_t seventh_rank(struct psion_position *eng, uint16_t score, uint8_t mask,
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
        if (CELL(eng, sq).piece == 0) {
            /* Can one of the side's pieces stop it: the first slot of the
             * side's list on the board (its square word & 11h is 0: a
             * captured piece's is 5ABA), with a value, and below 10h? */
            const struct pieces *list = PIECES(eng, black);
            int n = POSV(eng)->first[black];
            uint8_t v;
            for (;; n++) {
                if (n > 15)
                    psion_fault(SLOT_AT(black, n), "evaluation: past the piece list");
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
                    if (att_word(eng, own, sq) == 0) {
                        /* The square ahead safe, with the pawn off its
                         * square? */
                        int behind = sq + (black ? 0x20 : -0x20);
                        uint16_t pawn = cell_word(eng, behind);
                        set_cell(eng, behind, 0);
                        uint8_t slot_found;
                        int attacked = attacked_by(eng, black, sq, &slot_found);
                        set_cell(eng, behind, pawn);
                        if (!attacked)
                            score = (uint16_t)(score + sgn * 0x20);
                    }
                } else if (ATTACKS(eng, own, sq).steps == 0 ||
                           ATTACKS(eng, opp, sq).steps != 0) {
                    score = (uint16_t)(score + sgn * 0x48);
                }
            } else {
                SCRATCH(eng)->marks |= 0x18;
                if (v == 0) {
                    if (ATTACKS(eng, opp, sq).steps != 0) {
                        score = (uint16_t)(score + sgn * 0x48);
                    } else {
                        uint8_t a = black
                            ? (uint8_t)(ATTACKS(eng, 1, sq + 0x1E).steps | ATTACKS(eng, 1, sq).steps | ATTACKS(eng, 1, sq + 0x22).steps)
                            : (uint8_t)(ATTACKS(eng, 0, sq - 0x1E).steps | ATTACKS(eng, 0, sq).steps | ATTACKS(eng, 0, sq - 0x22).steps);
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

/* 2A8A..2B0A: the pawn structure, from the masks per file (bytes at
 * 5A52..: for each of the 5 groups, the sides' pawns), through the tables
 * at 6A00..6D00. The result is kept at 5A60 while the pawns do not change
 * (5A61 clear); the score gets it, and the material balance (5A42). */
static uint16_t pawn_structure(struct psion_searcher *eng, uint16_t score)
{
    uint8_t side = PSTATE(eng)->side;
    if (side & 0x80)
        SCRATCH(eng)->mark |= 0x10;
    uint16_t kept = (uint16_t)(POSV(eng)->pawn_score | POSV(eng)->last_file << 8);
    uint8_t value = (uint8_t)kept;
    if ((kept >> 8) != 0) {
        uint8_t lo_mask, hi_mask;
        if (side & 0x40) {
            /* The pawns on the seventh rank: black's (5A52), white's
             * (5A5D). */
            const uint8_t *files = POSV(eng)->pawn_files;    /* 5A50.. */
            uint8_t black7 = files[2], white7 = files[0x0D];
            if (black7 | white7) {
                score = seventh_rank(PSION_POS(eng), score, white7, 0, side);
                score = seventh_rank(PSION_POS(eng), score, black7, 1, side);
            } else {
                POSV(eng)->last_file = 0;
            }
            /* 2AB3: the files' masks through the table at 6D00: for each
             * group, a pawn's file against its neighbours'. */
            int p = 3;
            uint8_t a = files[p++];
            uint8_t acc_and = a, acc_or = a, isol = 0xFF, both = black7;
            lo_mask = black7;
            for (int i = 0; i < 5; i++) {
                isol &= eval8(eng, (uint16_t)(0x6D00 + a));
                a = files[p];
                lo_mask |= a;
                acc_and &= eval8(eng, (uint16_t)(0x6D00 + a));
                both |= (uint8_t)(files[p++] & isol);
                a = files[p++];
                acc_and |= a;
                acc_or |= a;
            }
            value = (uint8_t)(eval8(eng, (uint16_t)(0x6C00 + both)) - eval8(eng, (uint16_t)(0x6C00 + acc_and)));
            hi_mask = acc_or;
        } else {
            /* 2AE7: no pawn can promote soon: the masks or'ed. */
            const uint8_t *files = POSV(eng)->pawn_files;    /* 5A50.. */
            uint16_t m = 0;
            for (int k = 2; k < 0x0E; k += 2)
                m |= (uint16_t)(files[k] | files[k + 1] << 8);
            lo_mask = (uint8_t)m;
            hi_mask = (uint8_t)(m >> 8);
            value = 0;
        }
        /* 2AFA */
        value = (uint8_t)(value + eval8(eng, (uint16_t)(0x6B00 + lo_mask)) - eval8(eng, (uint16_t)(0x6A00 + hi_mask)));
        POSV(eng)->pawn_score = value;
    }
    score = (uint16_t)(score + (int16_t)(int8_t)value);
    return (uint16_t)(score + POSV(eng)->balance);
}

/* --- 4. The exchanges --------------------------------------------- */

/* 2B8E..2BE2: what the piece (worth value) can lose on its square, from
 * the attackers (the opponent's; low byte: the first wave, high: the
 * second) and the defenders (its own, the same). An attack count indexes
 * the table at 6800 (the value of the least piece among them) and 6900
 * (the count without it). Each recapture costs the score 1, an
 * undefended piece 714A. Returns 1 with the threat (what the piece
 * loses), or 0 if it loses nothing. */
static int exchange(struct psion_searcher *eng, uint8_t value, uint16_t attackers, uint16_t defenders,
                    uint16_t *score, uint8_t *threat)
{
    uint8_t att = (uint8_t)attackers, att2 = (uint8_t)(attackers >> 8);
    uint8_t def = (uint8_t)defenders, def2 = (uint8_t)(defenders >> 8);
    uint8_t gain = value, best = value, floor = 0xFF, piece;
    if ((def & 0xC0) == 0)
        *score = (uint16_t)(*score - VARS(eng)->phase);
    piece = def;
    if (piece == 0) {
        piece = def2;
        def2 = 0;
        *score = (uint16_t)(*score - 1);
    }
    /* The least attacker takes. */
    { uint8_t t = att; att = piece; piece = t; }
    gain = (uint8_t)(gain - eval8(eng, (uint16_t)(0x6800 + piece)));
    if (gain & 0x80)
        goto next_attacker;
lower_floor:
    floor = gain;
next_attacker:
    piece = eval8(eng, (uint16_t)(0x6900 + piece));
    if (piece == 0) {
        piece = att2;
        if (piece == 0)
            goto settled;
        att2 = 0;
    }
    *score = (uint16_t)(*score - 1);
    /* The least defender takes back. */
    { uint8_t t = att; att = piece; piece = t; }
    gain = (uint8_t)(gain + eval8(eng, (uint16_t)(0x6800 + piece)));
    if ((uint8_t)(gain - best) & 0x80) {
        if ((uint8_t)(gain - floor) & 0x80)
            goto settled;
        best = gain;
    }
    piece = eval8(eng, (uint16_t)(0x6900 + piece));
    if (piece == 0) {
        piece = def2;
        if (piece == 0) {
            *threat = best;
            return 1;
        }
        def2 = 0;
        *score = (uint16_t)(*score - 1);
    }
    /* The next attacker takes again. */
    { uint8_t t = att; att = piece; piece = t; }
    gain = (uint8_t)(gain - eval8(eng, (uint16_t)(0x6800 + piece)));
    if ((uint8_t)(gain - floor) & 0x80)
        goto next_attacker;
    if ((uint8_t)(gain - best) & 0x80)
        goto lower_floor;
    *threat = best;
    return 1;
settled:
    *threat = floor;
    return !(floor & 0x80);
}

/* 2BE4..2C48: keep the threat among the two largest of the side (702/703
 * for the side to move, 704/705 for the other; 706: the square of the
 * largest). A threat to the piece that gives check (0708) counts 2 more. */
static void record_threat(struct psion_position *eng, uint8_t threat, uint8_t sq)
{
    uint8_t flags = SCRATCH(eng)->mark;
    if (!(flags & 0x10)) {
        if (flags == sq) {
            threat = (uint8_t)(threat + 2);
            SCRATCH(eng)->marks |= 0x40;
        }
        uint8_t first = SCRATCH(eng)->mine[0];
        if (threat >= first) {
            SCRATCH(eng)->mine[0] = threat;
            SCRATCH(eng)->mine[1] = first;
            SCRATCH(eng)->threat_sq = sq;
        } else if (threat > SCRATCH(eng)->mine[1]) {
            SCRATCH(eng)->mine[1] = threat;
        }
    } else {
        uint8_t first = SCRATCH(eng)->theirs[0];
        if (threat > first) {
            SCRATCH(eng)->theirs[0] = threat;
            SCRATCH(eng)->theirs[1] = first;
        } else if (threat > SCRATCH(eng)->theirs[1]) {
            SCRATCH(eng)->theirs[1] = threat;
        }
    }
}

/* A square's word in the sliders' table (RAYS), and cleared. */
static uint16_t take_rays(struct psion_position *eng, int black, int sq)
{
    struct ray *r = &RAYS(eng, black, sq);
    uint16_t w = (uint16_t)(r->first | r->xray << 8);
    r->first = r->xray = 0;
    return w;
}

/* 2B29..2B4A (white) and 2B6D..2B8C (black): the side's pieces, from its
 * first slot (5A44, 5A46) to the first attacked one without a value (the
 * low byte of its flags: the king's): for each attacked piece, what it
 * can lose. Both sides' sliders' tables (RAYS: the first wave) are
 * cleared on the way; the attack tables (ATTACKS) are the second wave.
 * A captured piece's square is -46h (5ABA), whose RAYS are between the
 * guards and the sliders' table. */
static uint16_t exchanges(struct psion_searcher *eng, uint16_t score, int black)
{
    const struct pieces *list = PIECES(eng, black);
    for (int n = POSV(eng)->first[black];; n++) {
        if (n > 15)
            psion_fault(SLOT_AT(black, n), "evaluation: past the piece list");
        int sq = SQUARE_OF(eng, black, n);
        uint16_t att = take_rays(PSION_POS(eng), !black, sq);
        att = (uint16_t)(att + att_word(PSION_POS(eng), !black, sq));
        if (att != 0 && (att & 0xFF) == 0)
            att = (uint16_t)((att >> 8) & 0xC0);    /* only the second wave */
        if (att == 0) {
            take_rays(PSION_POS(eng), black, sq);
            continue;
        }
        uint8_t value = (uint8_t)list->flags[n];
        if (value == 0)
            return score;
        uint16_t def = take_rays(PSION_POS(eng), black, sq);
        def = (uint16_t)(def + att_word(PSION_POS(eng), black, sq));
        uint8_t threat = value;
        if (def == 0 || exchange(PSION_SEARCH(eng), value, att, def, &score, &threat))
            record_threat(PSION_POS(eng), threat, (uint8_t)sq);
    }
}

/* --- 5. The score ------------------------------------------------- */

/* 2C4A..2CDD: the score for the side to move (DI), from the score so far
 * (BP), less twice the largest threat to the side to move and once the
 * second, plus the opponent's threats' share; and the flags for the move
 * in its entry in the move list. The results (struct eval), Lang's
 * registers for the search: BP the score, DI the score with the
 * threats, CX the score before them, BX 704C + the ply and DX the bound
 * below it. */
static void score(struct psion_searcher *eng, struct eval *e, uint16_t bp)
{
    uint16_t mine = (uint16_t)(SCRATCH(eng)->mine[0] | SCRATCH(eng)->mine[1] << 8);
    uint16_t theirs = (uint16_t)(SCRATCH(eng)->theirs[0] | SCRATCH(eng)->theirs[1] << 8);
    uint16_t flags = (uint16_t)(SCRATCH(eng)->mark | SCRATCH(eng)->marks << 8);
    if (flags & 0x10) {
        flags = (uint16_t)(flags & 0xFFEF);
        bp = (uint16_t)-bp;
    }
    uint16_t before = bp;
    uint16_t entry_flags = (flags & 0x8000) ? flags
                         : (uint16_t)((flags & 0xFF00) | SCRATCH(eng)->threat_sq);
    uint16_t di;
    uint8_t largest = (uint8_t)mine;
    if (largest == 0) {
        di = bp;
        if ((uint8_t)theirs == 0)
            goto done;
        if (flags & 0x8000)
            bp = (uint16_t)(bp + 1);
        di = (uint16_t)(di + 2 * (uint8_t)theirs);
        goto more;
    }
    /* The side to move's largest threat counts twice, the second once. */
    bp = (uint16_t)(bp - 2 * largest);
    entry_flags |= 0x10;
    bp = (uint16_t)(bp - (uint8_t)(mine >> 8));
    di = bp;
    if ((uint8_t)theirs == 0)
        goto done;
    di = (uint16_t)(di + 2 * (uint8_t)theirs);
    if (entry_flags & 0x4000) {
        entry_flags |= 0x3000;
        goto last_move;
    }
more:
    bp = (uint16_t)(bp + 2);
    entry_flags |= 0x3000;
    if ((theirs >> 8) == 0)
        goto last_move;
    bp = (uint16_t)(bp + 3);
    if (!((uint8_t)((theirs >> 8) - 0x10) & 0x80))
        bp = (uint16_t)(bp + 2);
    if (STATE(eng)->last.flags & 0xB0)
        goto done;
last_move:
    if (STATE(eng)->last.target & 0x10)
        entry_flags &= 0xDFFF;
done:
    e->score = bp;
    e->threats = di;
    e->before = before;
    ENTRY(eng, e->entry)->target = (uint8_t)entry_flags;
    ENTRY(eng, e->entry)->flags |= (uint8_t)(entry_flags >> 8);
    e->bound_p2 = (uint16_t)(PLY2(eng) + 2);
    e->bound = BOUND(eng, PLY2(eng));
}

/* 2A3B: the black king's handler, which finishes the evaluation. */
void eval_finish(struct psion_searcher *eng, struct eval *e)
{
    uint16_t score_so_far = king_safety(PSION_SEARCH(eng), e->score);
    work_list(PSION_POS(eng), e);
    score_so_far = pawn_structure(PSION_SEARCH(eng), score_so_far);
    score_so_far = exchanges(PSION_SEARCH(eng), score_so_far, 0);
    /* 2B50: the other side. */
    SCRATCH(eng)->mark ^= 0x10;
    score_so_far = exchanges(PSION_SEARCH(eng), (uint16_t)-score_so_far, 1);
    score(PSION_SEARCH(eng), e, score_so_far);
}
