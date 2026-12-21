/* Richard Lang's per-ply routines of the search (Psion Chess 2.13,
 * 0259:1633..1639 and 17F3..195A, with the test after a move, 17F6),
 * rewritten by hand from the lifted code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The table at 5A94 holds a routine for each ply (built by 195B, see
 * docs/porting/stack.md, pattern 4). The search calls it after making a move: it
 * evaluates the position (2974) and, from the evaluation, the ply's
 * bounds and the move's and the position's flags (the entry's fourth
 * byte; 5A71, the threats), decides:
 *   PLY_DONE    this move is done: unmake, next move
 *   PLY_DEEPER  search deeper
 *   PLY_CUTOFF  a cutoff
 * and may mark the move (bit 2 of its fourth byte: searched deeper
 * later). The scores are biased by 8000h and compared unsigned.
 *
 *   1633  evaluate, then deeper
 *   1821  the quiescence of captures: stop at a score beyond the bound,
 *         else by the checks and the threats
 *   186D  the same, with the extensions of 1895
 *   1895  a margin of 5 (3 without threats) against the bound, then of
 *         60 for a check, and of 10 less the score before the threats
 *   18DA  a margin of 8 against the bound and 20 more, by the threats
 *   18FC  a margin of 23 (or 64) against the ply's own bound
 *   1919  a margin of 44 against it, or the score before the threats more
 *   1934  a margin of 96, likewise
 *
 * The decisions are plain C (struct ply_eval in, enum ply_decision out,
 * engine/handwritten.h); ply_decide() takes a routine by its address at
 * its entry + 3 (the evaluation done). The search (engine/search.c,
 * ply_step) evaluates first for the routines at their entry, and has the
 * routines that can end a ply's search (175A, 1778, 1796).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

static uint8_t move_flags(struct psion_searcher *eng, const struct ply_eval *p) { return ENTRY(eng, p->entry)->flags; }

static void mark(struct psion_searcher *eng, const struct ply_eval *p)
{
    ENTRY(eng, p->entry)->flags = (uint8_t)(move_flags(PSION_SEARCH(eng), p) | 0x04);
}

/* ja: a above b, unsigned */
static int above(uint16_t a, uint16_t b) { return a > b; }

/* 1926, 194E: within the margin of the ply's own bound, with the score or
 * the score before the threats (of); then done unless the move has any of
 * the flags in mask. */
static enum ply_decision within_bound(struct psion_searcher *eng, const struct ply_eval *p, uint16_t margin,
                                      uint16_t of, uint8_t mask)
{
    if (above((uint16_t)(margin + of), BOUND(eng, p->bound_p2)))
        return PLY_DEEPER;
    return (move_flags(PSION_SEARCH(eng), p) & mask) ? PLY_DEEPER : PLY_DONE;
}

/* 1937: a margin of 96: with the score for a capture (bit 6), else with
 * the score before the threats. */
static enum ply_decision margin_96(struct psion_searcher *eng, struct ply_eval *p)
{
    if (move_flags(PSION_SEARCH(eng), p) & 0x40)
        return within_bound(PSION_SEARCH(eng), p, 0x60, p->score, 0xB8);
    return within_bound(PSION_SEARCH(eng), p, 0x60, p->before, 0xB8);
}

/* 191C: a margin of 44. */
static enum ply_decision margin_44(struct psion_searcher *eng, struct ply_eval *p)
{
    if (move_flags(PSION_SEARCH(eng), p) & 0x40)
        return within_bound(PSION_SEARCH(eng), p, 0x2C, p->score, 0xA8);
    return within_bound(PSION_SEARCH(eng), p, 0x2C, p->before, 0xB8);
}

/* 18FF: a margin of 23 (for a capture), else of 64. */
static enum ply_decision margin_23(struct psion_searcher *eng, struct ply_eval *p)
{
    if (move_flags(PSION_SEARCH(eng), p) & 0x40)
        return within_bound(PSION_SEARCH(eng), p, 0x17, p->score, 0xA8);
    return within_bound(PSION_SEARCH(eng), p, 0x40, p->score, 0xA8);
}

/* 18C8 (with_bit3), 18CC: by the threats (5A71): a threat of bit 3, or of
 * 20h with the move having it too, goes deeper, marked; else a cutoff. */
static enum ply_decision by_threats(struct psion_searcher *eng, struct ply_eval *p, uint8_t threat, int with_bit3)
{
    if (with_bit3 && (threat & 0x08)) {
        mark(PSION_SEARCH(eng), p);
        return PLY_DEEPER;
    }
    uint8_t t = threat & 0x60;
    if (t == 0x20 && (move_flags(PSION_SEARCH(eng), p) & t)) {
        mark(PSION_SEARCH(eng), p);
        return PLY_DEEPER;
    }
    return PLY_CUTOFF;
}

/* 18DD: a margin of 8 against the bound below, and 20 more. */
static enum ply_decision margin_8(struct psion_searcher *eng, struct ply_eval *p)
{
    if (above((uint16_t)(8 - p->score), p->bound))
        return margin_96(PSION_SEARCH(eng), p);
    uint8_t threat = STATE(eng)->last.flags;
    if ((threat & 0xB8) == 0)
        return PLY_CUTOFF;
    if (threat & 0x80)
        return margin_96(PSION_SEARCH(eng), p);
    if ((uint16_t)(8 - p->score - p->bound + 0x14) & 0x8000)
        mark(PSION_SEARCH(eng), p);
    return PLY_DEEPER;
}

/* 1898: a margin of 5 (3 without threats of A8h) against the bound below,
 * then of 60 for a check by both (C0h); then (18B9) a margin of 10 less
 * the score before the threats marks the move; then 18FF. */
static enum ply_decision margin_5(struct psion_searcher *eng, struct ply_eval *p)
{
    uint8_t threat = STATE(eng)->last.flags;
    uint16_t m = (threat & 0xA8) ? 5 : 3;
    if (!above((uint16_t)(m - p->score), p->bound)) {
        if (!(threat & 0x80))
            return by_threats(PSION_SEARCH(eng), p, threat, 1);
        if ((threat & 0xC0) == 0xC0 && !above((uint16_t)(0x3C - p->score), p->bound))
            return by_threats(PSION_SEARCH(eng), p, threat, 1);
    }
    if (!above((uint16_t)(0x0A - p->before), p->bound))
        mark(PSION_SEARCH(eng), p);
    return margin_23(PSION_SEARCH(eng), p);
}

/* 17F6: after the search of a move (here from 186D, with value 0Ch):
 * marked and deeper within the bound below; else by the move's flags and
 * the ply's own bound. */
static enum ply_decision after_move(struct psion_searcher *eng, struct ply_eval *p, uint16_t value)
{
    if (!above((uint16_t)(value - p->before), p->bound)) {
        mark(PSION_SEARCH(eng), p);
        return PLY_DEEPER;
    }
    uint8_t flags = move_flags(PSION_SEARCH(eng), p);
    if (flags & 0x80)
        return PLY_DEEPER;
    uint16_t best = above(p->before, p->threats) ? p->before : p->threats;
    if (!above(best, BOUND(eng, p->bound_p2)))
        return PLY_DONE;
    if (flags & 0x70)
        return PLY_DEEPER;
    p->score = (uint16_t)-p->score;
    return above(p->score, BOUND(eng, p->bound_p2)) ? PLY_DEEPER : PLY_DONE;
}

/* 1870: the quiescence with the extensions: beyond the bound below,
 * 17F6; else by the threats. */
static enum ply_decision quiescence_checks(struct psion_searcher *eng, struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (above(p->score, p->bound))
        return after_move(PSION_SEARCH(eng), p, 0x0C);
    uint8_t threat = STATE(eng)->last.flags;
    if ((threat & 0x88) == 0)
        return by_threats(PSION_SEARCH(eng), p, threat, 0);
    if (!(threat & 0x40) || (move_flags(PSION_SEARCH(eng), p) & 0x40)) {
        mark(PSION_SEARCH(eng), p);
        return PLY_DEEPER;
    }
    return by_threats(PSION_SEARCH(eng), p, threat, 1);
}

/* 1824: the quiescence of captures. */
static enum ply_decision quiescence(struct psion_searcher *eng, struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (above(p->score, p->bound)) {
        /* 184D: a score beyond the bound below. */
        uint8_t flags = move_flags(PSION_SEARCH(eng), p);
        if (flags & 0x80)
            return PLY_DEEPER;
        p->score = (uint16_t)-p->score;
        if (above(p->score, BOUND(eng, p->bound_p2)))
            return PLY_DEEPER;
        if (flags & 0x08)
            return PLY_DEEPER;
        if (!above(p->threats, BOUND(eng, p->bound_p2)))
            return PLY_DONE;
        if (flags & 0x40)
            return (ENTRY(eng, p->entry)->to & 0x01) ? PLY_DEEPER : PLY_DONE;
        return (flags & 0x20) ? PLY_DEEPER : PLY_DONE;
    }
    uint8_t threat = (uint8_t)(STATE(eng)->last.flags & 0xF8);
    if (threat == 0)
        return PLY_CUTOFF;
    if (threat & 0x80) {
        if (threat & 0x40)
            mark(PSION_SEARCH(eng), p);
        return PLY_DEEPER;
    }
    if (threat == 0x40)
        return PLY_CUTOFF;
    if (threat > 0x40 || threat == 0x10)
        mark(PSION_SEARCH(eng), p);
    return PLY_DEEPER;
}

static enum ply_decision deeper(struct ply_eval *p)
{
    (void)p;
    return PLY_DEEPER;
}

/* The routine at its entry + 3 (the evaluation done): its decision on
 * p (the score as it leaves it), or 0 if `at` is not one of these. */
int ply_decide(struct psion_searcher *eng, uint16_t at, struct ply_eval *p, enum ply_decision *d)
{
    switch (at) {
    case 0x1636: *d = deeper(p); return 1;
    case 0x1824: *d = quiescence(PSION_SEARCH(eng), p); return 1;
    case 0x1870: *d = quiescence_checks(PSION_SEARCH(eng), p); return 1;
    case 0x1898: *d = margin_5(PSION_SEARCH(eng), p); return 1;
    case 0x18DD: *d = margin_8(PSION_SEARCH(eng), p); return 1;
    case 0x18FF: *d = margin_23(PSION_SEARCH(eng), p); return 1;
    case 0x191C: *d = margin_44(PSION_SEARCH(eng), p); return 1;
    case 0x1937: *d = margin_96(PSION_SEARCH(eng), p); return 1;
    }
    return 0;
}
