/* The per-ply routines of Richard Lang's search (Psion Chess 2.13): what to
 * do with a move just made.
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * Each ply has a routine (PLY_ROUTINE(), set by ply_schedule()). The search
 * calls it after making a move: from the evaluation of the position, the
 * ply's bounds and the move's and the position's flags (the entry's flags;
 * the threats, in the state's last move) it decides:
 *   PLY_DONE    this move is done: unmake, next move
 *   PLY_DEEPER  search deeper
 *   PLY_CUTOFF  a cutoff
 * and may mark the move (bit 2 of its flags: searched deeper later). The
 * scores are biased by 8000h and compared unsigned.
 *
 * The routines, the most selective last:
 * - deeper: every move;
 * - margin_96(), margin_44(), margin_23(): deeper within a margin of the
 *   ply's own bound (96, 44, 23 or 64);
 * - margin_8(): a margin of 8 against the bound below, and 20 more, by the
 *   threats;
 * - margin_5(): a margin of 5 (3 without threats) against the bound below,
 *   then of 60 for a check;
 * - quiescence_checks(): the quiescence of captures, extended by checks and
 *   threats;
 * - quiescence(): the quiescence of captures: stops at a score beyond the
 *   bound below, else by the checks and the threats.
 *
 * ply_decide() takes a routine with the evaluation done. The search
 * (ply_step() in psion_engine/search.c) evaluates first, and has the routines
 * that can end a ply's search.
 */
#include "psion_engine.h"
#include "search.h"
#include "vars_searcher.h"

static uint8_t move_flags(struct psion_searcher *sr, const struct ply_eval *p) { return ENTRY(sr, p->entry)->flags; }

static void mark(struct psion_searcher *sr, const struct ply_eval *p)
{
    ENTRY(sr, p->entry)->flags = (uint8_t)(move_flags(sr, p) | 0x04);
}

/* a above b, unsigned */
static int above(uint16_t a, uint16_t b) { return a > b; }

/* Within the margin of the ply's own bound, with the score or
 * the score before the threats (of); then done unless the move has any of
 * the flags in mask. */
static enum ply_decision within_bound(struct psion_searcher *sr, const struct ply_eval *p, uint16_t margin,
                                      uint16_t of, uint8_t mask)
{
    if (above((uint16_t)(margin + of), BOUND(sr, p->bound_p2)))
        return PLY_DEEPER;
    return (move_flags(sr, p) & mask) ? PLY_DEEPER : PLY_DONE;
}

/* A margin of 96: with the score if the moved piece can be taken (bit 6),
 * else with the score before the threats. */
static enum ply_decision margin_96(struct psion_searcher *sr, struct ply_eval *p)
{
    if (move_flags(sr, p) & 0x40)
        return within_bound(sr, p, 0x60, p->score, 0xB8);
    return within_bound(sr, p, 0x60, p->before, 0xB8);
}

/* A margin of 44. */
static enum ply_decision margin_44(struct psion_searcher *sr, struct ply_eval *p)
{
    if (move_flags(sr, p) & 0x40)
        return within_bound(sr, p, 0x2C, p->score, 0xA8);
    return within_bound(sr, p, 0x2C, p->before, 0xB8);
}

/* A margin of 23 if the moved piece can be taken, else of 64. */
static enum ply_decision margin_23(struct psion_searcher *sr, struct ply_eval *p)
{
    if (move_flags(sr, p) & 0x40)
        return within_bound(sr, p, 0x17, p->score, 0xA8);
    return within_bound(sr, p, 0x40, p->score, 0xA8);
}

/* By the threats: a threat of bit 3 (with_bit3), or of 20h with the move
 * having it too, goes deeper, marked; else a cutoff. */
static enum ply_decision by_threats(struct psion_searcher *sr, struct ply_eval *p, uint8_t threat, int with_bit3)
{
    if (with_bit3 && (threat & 0x08)) {
        mark(sr, p);
        return PLY_DEEPER;
    }
    uint8_t t = threat & 0x60;
    if (t == 0x20 && (move_flags(sr, p) & t)) {
        mark(sr, p);
        return PLY_DEEPER;
    }
    return PLY_CUTOFF;
}

/* A margin of 8 against the bound below, and 20 more. */
static enum ply_decision margin_8(struct psion_searcher *sr, struct ply_eval *p)
{
    if (above((uint16_t)(8 - p->score), p->bound))
        return margin_96(sr, p);
    uint8_t threat = STATE(sr)->last.flags;
    if ((threat & 0xB8) == 0)
        return PLY_CUTOFF;
    if (threat & 0x80)
        return margin_96(sr, p);
    if ((uint16_t)(8 - p->score - p->bound + 0x14) & 0x8000)
        mark(sr, p);
    return PLY_DEEPER;
}

/* A margin of 5 (3 without threats of A8h) against the bound below, then of
 * 60 for a check by both (C0h); then a margin of 10 less the score before the
 * threats marks the move; then margin_23(). */
static enum ply_decision margin_5(struct psion_searcher *sr, struct ply_eval *p)
{
    uint8_t threat = STATE(sr)->last.flags;
    uint16_t m = (threat & 0xA8) ? 5 : 3;
    if (!above((uint16_t)(m - p->score), p->bound)) {
        if (!(threat & 0x80))
            return by_threats(sr, p, threat, 1);
        if ((threat & 0xC0) == 0xC0 && !above((uint16_t)(0x3C - p->score), p->bound))
            return by_threats(sr, p, threat, 1);
    }
    if (!above((uint16_t)(0x0A - p->before), p->bound))
        mark(sr, p);
    return margin_23(sr, p);
}

/* A score beyond the bound below: marked and deeper within `value` of it;
 * else by the move's flags and the ply's own bound. */
static enum ply_decision after_move(struct psion_searcher *sr, struct ply_eval *p, uint16_t value)
{
    if (!above((uint16_t)(value - p->before), p->bound)) {
        mark(sr, p);
        return PLY_DEEPER;
    }
    uint8_t flags = move_flags(sr, p);
    if (flags & 0x80)
        return PLY_DEEPER;
    uint16_t best = above(p->before, p->threats) ? p->before : p->threats;
    if (!above(best, BOUND(sr, p->bound_p2)))
        return PLY_DONE;
    if (flags & 0x70)
        return PLY_DEEPER;
    p->score = (uint16_t)-p->score;
    return above(p->score, BOUND(sr, p->bound_p2)) ? PLY_DEEPER : PLY_DONE;
}

/* The quiescence with the extensions: beyond the bound below, after_move();
 * else by the threats. */
static enum ply_decision quiescence_checks(struct psion_searcher *sr, struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (above(p->score, p->bound))
        return after_move(sr, p, 0x0C);
    uint8_t threat = STATE(sr)->last.flags;
    if ((threat & 0x88) == 0)
        return by_threats(sr, p, threat, 0);
    if (!(threat & 0x40) || (move_flags(sr, p) & 0x40)) {
        mark(sr, p);
        return PLY_DEEPER;
    }
    return by_threats(sr, p, threat, 1);
}

/* The quiescence of captures. */
static enum ply_decision quiescence(struct psion_searcher *sr, struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (above(p->score, p->bound)) {
        /* A score beyond the bound below. */
        uint8_t flags = move_flags(sr, p);
        if (flags & 0x80)
            return PLY_DEEPER;
        p->score = (uint16_t)-p->score;
        if (above(p->score, BOUND(sr, p->bound_p2)))
            return PLY_DEEPER;
        if (flags & 0x08)
            return PLY_DEEPER;
        if (!above(p->threats, BOUND(sr, p->bound_p2)))
            return PLY_DONE;
        if (flags & 0x40)
            return (ENTRY(sr, p->entry)->to & 0x01) ? PLY_DEEPER : PLY_DONE;
        return (flags & 0x20) ? PLY_DEEPER : PLY_DONE;
    }
    uint8_t threat = (uint8_t)(STATE(sr)->last.flags & 0xF8);
    if (threat == 0)
        return PLY_CUTOFF;
    if (threat & 0x80) {
        if (threat & 0x40)
            mark(sr, p);
        return PLY_DEEPER;
    }
    if (threat == 0x40)
        return PLY_CUTOFF;
    if (threat > 0x40 || threat == 0x10)
        mark(sr, p);
    return PLY_DEEPER;
}

static enum ply_decision deeper(struct ply_eval *p)
{
    (void)p;
    return PLY_DEEPER;
}

/* The routine's decision on p, the evaluation done (the score as it leaves
 * it); 0 if `at` is not one of these. */
int ply_decide(struct psion_searcher *sr, uint16_t at, struct ply_eval *p, enum ply_decision *d)
{
    switch (at) {
    case ROUTINE_DEEPER: *d = deeper(p); return 1;
    case ROUTINE_QUIESCENCE: *d = quiescence(sr, p); return 1;
    case ROUTINE_QUIESCENCE_CHECKS: *d = quiescence_checks(sr, p); return 1;
    case ROUTINE_MARGIN_5: *d = margin_5(sr, p); return 1;
    case ROUTINE_MARGIN_8: *d = margin_8(sr, p); return 1;
    case ROUTINE_MARGIN_23: *d = margin_23(sr, p); return 1;
    case ROUTINE_MARGIN_44: *d = margin_44(sr, p); return 1;
    case ROUTINE_MARGIN_96: *d = margin_96(sr, p); return 1;
    }
    return 0;
}
