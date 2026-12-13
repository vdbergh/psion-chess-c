/* Richard Lang's evaluation, its last part (Psion Chess 2.13,
 * 0259:2993..2A3B..2CDD, 2CDE..2E2D), rewritten by hand from the lifted
 * code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The evaluation (2974) runs the pieces' handlers in the order of the
 * piece lists (docs/stack.md, pattern 2). The black king's handler, at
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
 * The memory, and the registers the search reads (BP, DI, CX, SI, BX,
 * DX: see score()), are those of Lang's code; the check of each call
 * compares those (the evaluation's entry, 2974, names them in
 * tools/lift.py).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

/* PF after an operation with this 8-bit result: set if even parity. The
 * board's border squares have even parity, pieces odd. */
#define EVEN(x) (psion_parity[(uint8_t)(x)])

static uint16_t pop(struct psion_regs *r)
{
    uint16_t v = RW(r->sp);
    r->sp = (uint16_t)(r->sp + 2);
    return v;
}

/* --- 2. The work list --------------------------------------------- */

/* A pinned piece's attacks, except along its pin, come off its side's
 * attack table: the weight is subtracted at each square it attacks.
 * at is the piece's square (an address in the board at 5B00). */

static void unpin_hit(uint16_t sq, uint16_t table, uint16_t weight)
{
    set16((uint16_t)(sq + table), (uint16_t)(get16((uint16_t)(sq + table)) - weight));
}

/* 2993: a pinned slider. Its steps: the first as a word, the others as
 * bytes, ending in 0; along each, both ways, the first square that is not
 * empty. A step equal to the pin's (either sign) is skipped. Lang's code
 * walks with the step in AL and ORs the board's bytes into AH, so a first
 * step stored as a negative word stops after one square. */
static void unpin_slider(uint16_t at, uint16_t table, uint16_t steps,
                         uint16_t weight, uint8_t pin)
{
    if (pin & 0x80)
        pin = (uint8_t)-pin;
    uint16_t step = get16(steps);
    steps = (uint16_t)(steps + 2);
    uint16_t sq = at;
    for (;;) {
        if ((uint8_t)step != pin) {
            uint8_t hit;
            do {
                sq = (uint16_t)(sq + step);
                hit = (uint8_t)((step >> 8) | get8(sq));
                step = (uint16_t)((step & 0xFF) | hit << 8);
            } while (hit == 0);
            if (!EVEN(hit))
                unpin_hit(sq, table, weight);
            step = (uint16_t)(int16_t)(int8_t)step;
            sq = (uint16_t)(((sq - step) & 0xFF00) | (at & 0xFF));
            do {
                sq = (uint16_t)(sq - step);
                hit = (uint8_t)((step >> 8) | get8(sq));
                step = (uint16_t)((step & 0xFF) | hit << 8);
            } while (hit == 0);
            if (!EVEN(hit))
                unpin_hit(sq, table, weight);
            step = (uint16_t)(int16_t)(int8_t)step;
            sq = (uint16_t)(((sq + step) & 0xFF00) | (at & 0xFF));
        }
        uint8_t next = get8(steps);
        steps = (uint16_t)(steps + 1);
        step = (uint16_t)((step & 0xFF00) | next);
        if (next == 0)
            return;
    }
}

/* 29C4: a pinned knight: the squares of its steps (bytes, from 42h before
 * it, ending in 0). */
static void unpin_knight(uint16_t at, uint16_t table, uint16_t steps, uint16_t weight)
{
    uint16_t sq = (uint16_t)(at - 0x42);
    for (;;) {
        uint8_t hit = get8(sq);
        if (hit != 0 && !EVEN(hit))
            unpin_hit(sq, table, weight);
        uint8_t step = get8(steps);
        steps = (uint16_t)(steps + 1);
        if (step == 0)
            return;
        sq = (uint16_t)(sq + step);
    }
}

/* 29DF: a pinned pawn: its two captures (the steps s and s + 4; s is the
 * word in the piece's row itself), except one along the pin (either
 * sign). */
static void unpin_pawn(uint16_t at, uint16_t table, uint16_t step,
                       uint16_t weight, uint8_t pin)
{
    uint16_t sq = (uint16_t)(at + step);
    uint8_t s = (uint8_t)step;
    if (s != pin && s != (uint8_t)-pin) {
        uint8_t hit = get8(sq);
        if (hit != 0 && !EVEN(hit))
            unpin_hit(sq, table, weight);
        s = (uint8_t)(s + 4);
        if (s == (uint8_t)-pin || s == pin)
            return;
    }
    sq = (uint16_t)(sq + 4);
    uint8_t hit = get8(sq);
    if (hit != 0 && !EVEN(hit))
        unpin_hit(sq, table, weight);
}

/* 2A27..2A39, 2A11: the pinned pieces the sliders found, pushed on the
 * stack down to the zero that 2974 pushed: a square (high byte) and the
 * pin's step (low). If the same square comes again further down, the item
 * is dropped and the other gets step 1. Each piece's row in the table at
 * 077E (by its type) gives its attack table, its steps, its handler and
 * the weight of an attack. */
static void work_list(struct psion_regs *r)
{
    uint16_t item = pop(r);
    while (item != 0) {
        uint16_t p = r->sp;
        int dup = 0;
        for (;;) {
            uint16_t w = get16(p);
            p = (uint16_t)(p + 2);
            if (w == 0)
                break;
            if ((w >> 8) == (item >> 8)) {
                set8((uint16_t)(p - 2), 1);
                dup = 1;
                break;
            }
        }
        if (!dup) {
            uint16_t at = (uint16_t)(0x5B00 | (item >> 8));
            uint8_t pin = (uint8_t)item;
            uint16_t row = (uint16_t)((get8(at) & 0xB8) + 0x077E);
            uint16_t table = get16(row), steps = get16((uint16_t)(row + 2));
            uint16_t handler = get16((uint16_t)(row + 4));
            uint16_t weight = get16((uint16_t)(row + 6));
            switch (handler) {
            case 0x2993:
                unpin_slider(at, table, steps, weight, pin);
                break;
            case 0x29C4:
                unpin_knight(at, table, steps, weight);
                break;
            case 0x29DF:
                unpin_pawn(at, table, steps, weight, pin);
                break;
            default:
                psion_fault(handler, "evaluation: unknown item handler");
            }
        }
        item = pop(r);
    }
}

/* --- 1. King safety ----------------------------------------------- */

/* Whether a piece of the list at head (its head, 5A48 or 5A4A) attacks
 * the square at: 1B69. Returns 1 and the attacker's slot (low byte). */
static int attacked_by(struct psion_regs *r, uint16_t head, uint16_t at, uint8_t *slot)
{
    r->ax = head;
    r->bx = at;
    psion_lifted_call(0x1B69, 0x2CED, r);
    *slot = (uint8_t)r->dx;
    return !r->zf;
}

/* The king of the side that has just moved: the score (for the side to
 * move: halved by the phase's shift first) gets 2 less if the king is
 * attacked at all, and 8 more against it if by more than the sliders'
 * x-rays (the bits 15h of the count) or by more than one piece; else
 * 0708 notes the check and the checking piece's slot. */
static uint16_t king_safety(struct psion_regs *r, uint16_t score)
{
    uint8_t side = get8(V_SIDE);
    score = (uint16_t)((int16_t)score >> (side & 3));
    int white_to_move = !(side & 0x80);
    /* The other side's king, and the side to move's attacks on it: all
     * of them (300h/480h) and the direct ones (180h/190h). */
    uint16_t king = get16(white_to_move ? 0x67DE : 0x675E);
    uint8_t direct = get8((uint16_t)(king + (white_to_move ? 0x180 : 0x190)));
    uint8_t all = (uint8_t)(get8((uint16_t)(king + (white_to_move ? 0x300 : 0x480))) + direct);
    int sgn = white_to_move ? 1 : -1;
    r->bx = king;
    if (all == 0)
        return score;
    score = (uint16_t)(score + 2 * sgn);
    if (direct == 0) {
        set8(0x0709, 0x80);
        return score;
    }
    if (EVEN(direct & 0x15) || (uint8_t)(direct - all) != 0) {
        score = (uint16_t)(score + 8 * sgn);
        set16(0x0708, 0x9001);
        return score;
    }
    uint8_t slot;
    attacked_by(r, get16(white_to_move ? 0x5A48 : 0x5A4A), king, &slot);
    set16(0x0708, (uint16_t)(0x8000 | slot));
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
static uint16_t seventh_rank(struct psion_regs *r, uint16_t score, uint8_t mask,
                             int black, uint8_t side)
{
    if (mask == 0)
        return score;
    uint16_t sq = black ? 0x5B0E : 0x5BEE;
    int sgn = black ? 1 : -1;
    uint16_t own = black ? 0x480 : 0x300, opp = black ? 0x300 : 0x480;
    int to_move = black ? !(side & 0x80) : (side & 0x80) != 0;
    for (;;) {
        while (!(mask & 0x80)) {
            sq = (uint16_t)(sq - 2);
            mask = (uint8_t)(mask + mask);
        }
        if (get8(sq) == 0) {
            /* Can one of the side's pieces stop it: the first slot of the
             * side's list whose handler & 11h is 0, with a value, and
             * below 10h? */
            uint16_t slot = get16(black ? 0x5A46 : 0x5A44);
            uint8_t v;
            for (;;) {
                uint16_t handler = get16(slot);
                slot = (uint16_t)(slot + 2);
                if (handler & 0x11)
                    continue;
                v = get8((uint16_t)(slot + 0x1E));
                if (v == 0)
                    break;
                v = (uint8_t)(v - 0x10);
                if (!(v & 0x80))
                    break;
            }
            if (!to_move) {
                if (v != 0) {
                    score = (uint16_t)(score + sgn * 6);
                    if (get16((uint16_t)(sq + own)) == 0) {
                        /* The square ahead safe, with the pawn off its
                         * square? */
                        uint16_t behind = (uint16_t)(sq + (black ? 0x20 : -0x20));
                        uint16_t pawn = get16(behind);
                        set16(behind, 0);
                        uint8_t slot_found;
                        r->di = sq;
                        int attacked = attacked_by(r, get16(black ? 0x5A4A : 0x5A48), sq, &slot_found);
                        set16(behind, pawn);
                        if (!attacked)
                            score = (uint16_t)(score + sgn * 0x20);
                    }
                } else if (get8((uint16_t)(sq + own + 1)) == 0 ||
                           get8((uint16_t)(sq + opp + 1)) != 0) {
                    score = (uint16_t)(score + sgn * 0x48);
                }
            } else {
                set8(0x0709, (uint8_t)(get8(0x0709) | 0x18));
                if (v == 0) {
                    if (get8((uint16_t)(sq + opp + 1)) != 0) {
                        score = (uint16_t)(score + sgn * 0x48);
                    } else {
                        uint8_t a = black
                            ? (uint8_t)(get8((uint16_t)(sq + 0x49F)) | get8((uint16_t)(sq + 0x481)) | get8((uint16_t)(sq + 0x4A3)))
                            : (uint8_t)(get8((uint16_t)(sq + 0x2E3)) | get8((uint16_t)(sq + 0x301)) | get8((uint16_t)(sq + 0x2DF)));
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
static uint16_t pawn_structure(struct psion_regs *r, uint16_t score)
{
    uint8_t side = get8(V_SIDE);
    if (side & 0x80)
        set8(0x0708, (uint8_t)(get8(0x0708) | 0x10));
    uint16_t kept = get16(0x5A60);
    uint8_t value = (uint8_t)kept;
    if ((kept >> 8) != 0) {
        uint8_t lo_mask, hi_mask;
        if (side & 0x40) {
            /* The pawns on the seventh rank: black's (5A52), white's
             * (5A5D). */
            uint8_t black7 = get8(0x5A52), white7 = get8(0x5A5D);
            if (black7 | white7) {
                score = seventh_rank(r, score, white7, 0, side);
                score = seventh_rank(r, score, black7, 1, side);
            } else {
                set8(0x5A61, 0);
            }
            /* 2AB3: the files' masks through the table at 6D00: for each
             * group, a pawn's file against its neighbours'. */
            uint16_t p = 0x5A53;
            uint8_t a = get8(p++);
            uint8_t acc_and = a, acc_or = a, isol = 0xFF, both = black7;
            lo_mask = black7;
            for (int i = 0; i < 5; i++) {
                isol &= get8((uint16_t)(0x6D00 + a));
                a = get8(p);
                lo_mask |= a;
                acc_and &= get8((uint16_t)(0x6D00 + a));
                both |= (uint8_t)(get8(p++) & isol);
                a = get8(p++);
                acc_and |= a;
                acc_or |= a;
            }
            value = (uint8_t)(get8((uint16_t)(0x6C00 + both)) - get8((uint16_t)(0x6C00 + acc_and)));
            hi_mask = acc_or;
        } else {
            /* 2AE7: no pawn can promote soon: the masks or'ed. */
            uint16_t m = get16(0x5A52);
            for (int i = 0; i < 5; i++)
                m |= get16((uint16_t)(0x5A54 + 2 * i));
            lo_mask = (uint8_t)m;
            hi_mask = (uint8_t)(m >> 8);
            value = 0;
        }
        /* 2AFA */
        value = (uint8_t)(value + get8((uint16_t)(0x6B00 + lo_mask)) - get8((uint16_t)(0x6A00 + hi_mask)));
        set8(0x5A60, value);
    }
    score = (uint16_t)(score + (int16_t)(int8_t)value);
    return (uint16_t)(score + get16(0x5A42));
}

/* --- 4. The exchanges --------------------------------------------- */

/* 2B8E..2BE2: what the piece (worth value) can lose on its square, from
 * the attackers (the opponent's; low byte: the first wave, high: the
 * second) and the defenders (its own, the same). An attack count indexes
 * the table at 6800 (the value of the least piece among them) and 6900
 * (the count without it). Each recapture costs the score 1, an
 * undefended piece 714A. Returns 1 with the threat (what the piece
 * loses), or 0 if it loses nothing. */
static int exchange(uint8_t value, uint16_t attackers, uint16_t defenders,
                    uint16_t *score, uint8_t *threat)
{
    uint8_t att = (uint8_t)attackers, att2 = (uint8_t)(attackers >> 8);
    uint8_t def = (uint8_t)defenders, def2 = (uint8_t)(defenders >> 8);
    uint8_t gain = value, best = value, floor = 0xFF, piece;
    if ((def & 0xC0) == 0)
        *score = (uint16_t)(*score - get16(0x714A));
    piece = def;
    if (piece == 0) {
        piece = def2;
        def2 = 0;
        *score = (uint16_t)(*score - 1);
    }
    /* The least attacker takes. */
    { uint8_t t = att; att = piece; piece = t; }
    gain = (uint8_t)(gain - get8((uint16_t)(0x6800 + piece)));
    if (gain & 0x80)
        goto next_attacker;
lower_floor:
    floor = gain;
next_attacker:
    piece = get8((uint16_t)(0x6900 + piece));
    if (piece == 0) {
        piece = att2;
        if (piece == 0)
            goto settled;
        att2 = 0;
    }
    *score = (uint16_t)(*score - 1);
    /* The least defender takes back. */
    { uint8_t t = att; att = piece; piece = t; }
    gain = (uint8_t)(gain + get8((uint16_t)(0x6800 + piece)));
    if ((uint8_t)(gain - best) & 0x80) {
        if ((uint8_t)(gain - floor) & 0x80)
            goto settled;
        best = gain;
    }
    piece = get8((uint16_t)(0x6900 + piece));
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
    gain = (uint8_t)(gain - get8((uint16_t)(0x6800 + piece)));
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
static void record_threat(uint8_t threat, uint16_t slot)
{
    uint8_t flags = get8(0x0708);
    if (!(flags & 0x10)) {
        uint8_t sq = get8((uint16_t)(slot - 2));
        if (flags == sq) {
            threat = (uint8_t)(threat + 2);
            set8(0x0709, (uint8_t)(get8(0x0709) | 0x40));
        }
        uint8_t first = get8(0x0702);
        if (threat >= first) {
            set16(0x0702, (uint16_t)(threat | first << 8));
            set8(0x0706, sq);
        } else if (threat > get8(0x0703)) {
            set8(0x0703, threat);
        }
    } else {
        uint8_t first = get8(0x0704);
        if (threat > first)
            set16(0x0704, (uint16_t)(threat | first << 8));
        else if (threat > get8(0x0705))
            set8(0x0705, threat);
    }
}

/* 2B29..2B4A (white) and 2B6D..2B8C (black): the side's pieces, from its
 * list of squares (5A44, 5A46) to the first slot without a value (at
 * slot + 20h): for each attacked piece, what it can lose. Both sides'
 * attack tables are cleared on the way (180h/190h: the first wave,
 * 300h/480h: the second). */
static uint16_t exchanges(uint16_t score, int black)
{
    uint16_t mine = black ? 0x190 : 0x180, theirs = black ? 0x180 : 0x190;
    uint16_t mine2 = black ? 0x480 : 0x300, theirs2 = black ? 0x300 : 0x480;
    uint16_t slot = get16(black ? 0x5A46 : 0x5A44);
    for (;;) {
        uint16_t sq = get16(slot);
        slot = (uint16_t)(slot + 2);
        uint16_t att = get16((uint16_t)(sq + theirs));
        set16((uint16_t)(sq + theirs), 0);
        att = (uint16_t)(att + get16((uint16_t)(sq + theirs2)));
        if (att != 0 && (att & 0xFF) == 0)
            att = (uint16_t)((att >> 8) & 0xC0);    /* only the second wave */
        if (att == 0) {
            set16((uint16_t)(sq + mine), 0);
            continue;
        }
        uint8_t value = get8((uint16_t)(slot + 0x1E));
        if (value == 0)
            return score;
        uint16_t def = get16((uint16_t)(sq + mine));
        set16((uint16_t)(sq + mine), 0);
        def = (uint16_t)(def + get16((uint16_t)(sq + mine2)));
        uint8_t threat = value;
        if (def == 0 || exchange(value, att, def, &score, &threat))
            record_threat(threat, slot);
    }
}

/* --- 5. The score ------------------------------------------------- */

/* 2C4A..2CDD: the score for the side to move (DI), from the score so far
 * (BP), less twice the largest threat to the side to move and once the
 * second, plus the opponent's threats' share; and the flags for the move
 * in its entry in the move list (the entry pushed by 2974). The outputs
 * the search reads: BP, DI, CX (the score before the threats), SI (the
 * entry), BX (704C + the ply) and DX (the bound below it). */
static uint32_t score(struct psion_regs *r, uint16_t bp)
{
    uint16_t mine = get16(0x0702), theirs = get16(0x0704);
    uint16_t flags = get16(0x0708);
    if (flags & 0x10) {
        flags = (uint16_t)(flags & 0xFFEF);
        bp = (uint16_t)-bp;
    }
    uint16_t before = bp;
    uint16_t entry_flags = (flags & 0x8000) ? flags
                         : (uint16_t)((flags & 0xFF00) | get8(0x0706));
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
    if (get8(0x5A71) & 0xB0)
        goto done;
last_move:
    if (get8(V_LAST_MOVE + 2) & 0x10)
        entry_flags &= 0xDFFF;
done:
    r->bp = bp;
    r->di = di;
    r->cx = before;
    r->si = pop(r);
    set8((uint16_t)(r->si + 2), (uint8_t)entry_flags);
    set8((uint16_t)(r->si + 3), (uint8_t)(get8((uint16_t)(r->si + 3)) | entry_flags >> 8));
    r->bx = (uint16_t)(0x704C + get16(0x7076));
    r->dx = get16((uint16_t)(r->bx - 2));
    return HAND_RET;
}

/* 2A3B: the black king's handler, which finishes the evaluation. */
uint32_t psion_eval_finish(struct psion_regs *r)
{
    if (r->df)
        psion_fault(0x2A3B, "evaluation with the direction flag set");
    uint16_t score_so_far = king_safety(r, r->bp);
    work_list(r);
    score_so_far = pawn_structure(r, score_so_far);
    score_so_far = exchanges(score_so_far, 0);
    /* 2B50: the other side. */
    set8(0x0708, (uint8_t)(get8(0x0708) ^ 0x10));
    score_so_far = exchanges((uint16_t)-score_so_far, 1);
    return score(r, score_so_far);
}
