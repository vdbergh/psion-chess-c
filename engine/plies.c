/* Richard Lang's per-ply routines of the search (Psion Chess 2.13,
 * 0259:1633..1639 and 17F3..195A, with the test after a move, 17F6),
 * rewritten by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The table at 5A94 holds a routine for each ply (built by 195B, see
 * docs/stack.md, pattern 4). The search calls it after making a move: it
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
 * The decisions are plain C (struct ply_eval in, enum ply_decision out).
 * Each routine's entry (psion_ply_*) adapts them to Lang's registers, for
 * the search and the check of each call: the decision in ZF/SF (and AL),
 * the score in BP; the registers the search reads after (BX, DX, SI, BP)
 * are Lang's. Each routine's entry + 3 skips the evaluation (the search
 * uses it at 155B when it has evaluated already):
 * psion_ply_after_evaluation.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

enum ply_decision { PLY_DONE, PLY_DEEPER, PLY_CUTOFF };

/* What the per-ply routines read: the move's entry and the evaluation's
 * results as 2974 leaves them (BP, CX, DI), the ply's bound (DX: the one
 * below) and where its own is kept (BX). */
struct ply_eval {
    uint16_t entry;     /* SI: the move's entry in its list */
    uint16_t score;     /* BP: the evaluation, for the side that moved */
    uint16_t before;    /* CX: the score before the threats */
    uint16_t threats;   /* DI: the score with the threats */
    uint16_t bound;     /* DX: the bound below the ply */
    uint16_t bound_at;  /* BX: the ply's own bound is the word there */
};

static uint8_t move_flags(const struct ply_eval *p) { return get8((uint16_t)(p->entry + 3)); }

static void mark(const struct ply_eval *p)
{
    set8((uint16_t)(p->entry + 3), (uint8_t)(move_flags(p) | 0x04));
}

/* ja: a above b, unsigned */
static int above(uint16_t a, uint16_t b) { return a > b; }

/* 1926, 194E: within the margin of the ply's own bound, with the score or
 * the score before the threats (of); then done unless the move has any of
 * the flags in mask. */
static enum ply_decision within_bound(const struct ply_eval *p, uint16_t margin,
                                      uint16_t of, uint8_t mask)
{
    if (above((uint16_t)(margin + of), get16(p->bound_at)))
        return PLY_DEEPER;
    return (move_flags(p) & mask) ? PLY_DEEPER : PLY_DONE;
}

/* 1937: a margin of 96: with the score for a capture (bit 6), else with
 * the score before the threats. */
static enum ply_decision margin_96(struct ply_eval *p)
{
    if (move_flags(p) & 0x40)
        return within_bound(p, 0x60, p->score, 0xB8);
    return within_bound(p, 0x60, p->before, 0xB8);
}

/* 191C: a margin of 44. */
static enum ply_decision margin_44(struct ply_eval *p)
{
    if (move_flags(p) & 0x40)
        return within_bound(p, 0x2C, p->score, 0xA8);
    return within_bound(p, 0x2C, p->before, 0xB8);
}

/* 18FF: a margin of 23 (for a capture), else of 64. */
static enum ply_decision margin_23(struct ply_eval *p)
{
    if (move_flags(p) & 0x40)
        return within_bound(p, 0x17, p->score, 0xA8);
    return within_bound(p, 0x40, p->score, 0xA8);
}

/* 18C8 (with_bit3), 18CC: by the threats (5A71): a threat of bit 3, or of
 * 20h with the move having it too, goes deeper, marked; else a cutoff. */
static enum ply_decision by_threats(struct ply_eval *p, uint8_t threat, int with_bit3)
{
    if (with_bit3 && (threat & 0x08)) {
        mark(p);
        return PLY_DEEPER;
    }
    uint8_t t = threat & 0x60;
    if (t == 0x20 && (move_flags(p) & t)) {
        mark(p);
        return PLY_DEEPER;
    }
    return PLY_CUTOFF;
}

/* 18DD: a margin of 8 against the bound below, and 20 more. */
static enum ply_decision margin_8(struct ply_eval *p)
{
    if (above((uint16_t)(8 - p->score), p->bound))
        return margin_96(p);
    uint8_t threat = get8(0x5A71);
    if ((threat & 0xB8) == 0)
        return PLY_CUTOFF;
    if (threat & 0x80)
        return margin_96(p);
    if ((uint16_t)(8 - p->score - p->bound + 0x14) & 0x8000)
        mark(p);
    return PLY_DEEPER;
}

/* 1898: a margin of 5 (3 without threats of A8h) against the bound below,
 * then of 60 for a check by both (C0h); then (18B9) a margin of 10 less
 * the score before the threats marks the move; then 18FF. */
static enum ply_decision margin_5(struct ply_eval *p)
{
    uint8_t threat = get8(0x5A71);
    uint16_t m = (threat & 0xA8) ? 5 : 3;
    if (!above((uint16_t)(m - p->score), p->bound)) {
        if (!(threat & 0x80))
            return by_threats(p, threat, 1);
        if ((threat & 0xC0) == 0xC0 && !above((uint16_t)(0x3C - p->score), p->bound))
            return by_threats(p, threat, 1);
    }
    if (!above((uint16_t)(0x0A - p->before), p->bound))
        mark(p);
    return margin_23(p);
}

/* 17F6: after the search of a move (here from 186D, with value 0Ch):
 * marked and deeper within the bound below; else by the move's flags and
 * the ply's own bound. */
static enum ply_decision after_move(struct ply_eval *p, uint16_t value)
{
    if (!above((uint16_t)(value - p->before), p->bound)) {
        mark(p);
        return PLY_DEEPER;
    }
    uint8_t flags = move_flags(p);
    if (flags & 0x80)
        return PLY_DEEPER;
    uint16_t best = above(p->before, p->threats) ? p->before : p->threats;
    if (!above(best, get16(p->bound_at)))
        return PLY_DONE;
    if (flags & 0x70)
        return PLY_DEEPER;
    p->score = (uint16_t)-p->score;
    return above(p->score, get16(p->bound_at)) ? PLY_DEEPER : PLY_DONE;
}

/* 1870: the quiescence with the extensions: beyond the bound below,
 * 17F6; else by the threats. */
static enum ply_decision quiescence_checks(struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (above(p->score, p->bound))
        return after_move(p, 0x0C);
    uint8_t threat = get8(0x5A71);
    if ((threat & 0x88) == 0)
        return by_threats(p, threat, 0);
    if (!(threat & 0x40) || (move_flags(p) & 0x40)) {
        mark(p);
        return PLY_DEEPER;
    }
    return by_threats(p, threat, 1);
}

/* 1824: the quiescence of captures. */
static enum ply_decision quiescence(struct ply_eval *p)
{
    p->score = (uint16_t)-p->score;
    if (above(p->score, p->bound)) {
        /* 184D: a score beyond the bound below. */
        uint8_t flags = move_flags(p);
        if (flags & 0x80)
            return PLY_DEEPER;
        p->score = (uint16_t)-p->score;
        if (above(p->score, get16(p->bound_at)))
            return PLY_DEEPER;
        if (flags & 0x08)
            return PLY_DEEPER;
        if (!above(p->threats, get16(p->bound_at)))
            return PLY_DONE;
        if (flags & 0x40)
            return (get8(p->entry) & 0x01) ? PLY_DEEPER : PLY_DONE;
        return (flags & 0x20) ? PLY_DEEPER : PLY_DONE;
    }
    uint8_t threat = (uint8_t)(get8(0x5A71) & 0xF8);
    if (threat == 0)
        return PLY_CUTOFF;
    if (threat & 0x80) {
        if (threat & 0x40)
            mark(p);
        return PLY_DEEPER;
    }
    if (threat == 0x40)
        return PLY_CUTOFF;
    if (threat > 0x40 || threat == 0x10)
        mark(p);
    return PLY_DEEPER;
}

static enum ply_decision deeper(struct ply_eval *p)
{
    (void)p;
    return PLY_DEEPER;
}

/* --- Lang's registers -------------------------------------------- */

static struct ply_eval from_regs(const struct psion_regs *r)
{
    struct ply_eval p = { r->si, r->bp, r->cx, r->di, r->dx, r->bx };
    return p;
}

/* The decision in the flags (and AL), the score in BP. */
static uint32_t to_regs(struct psion_regs *r, const struct ply_eval *p, enum ply_decision d)
{
    r->bp = p->score;
    uint8_t al = d == PLY_DONE ? 0 : d == PLY_DEEPER ? 1 : 0x80;
    r->ax = (uint16_t)((r->ax & 0xFF00) | al);
    r->zf = d == PLY_DONE;
    r->sf = d == PLY_CUTOFF;
    r->cf = 0;
    r->pf = psion_parity[al];
    return HAND_RET;
}

static uint32_t run(struct psion_regs *r, enum ply_decision (*decide)(struct ply_eval *))
{
    struct ply_eval p = from_regs(r);
    return to_regs(r, &p, decide(&p));
}

/* call 2974 */
static void evaluate(struct psion_regs *r)
{
    if (psion_evaluate(r) != HAND_RET)
        psion_fault(0x2974, "2974 returned elsewhere");
}

#define PLY_ENTRY(name, decide) \
    uint32_t name(struct psion_regs *r) { evaluate(r); return run(r, decide); } \
    static uint32_t name##_evaluated(struct psion_regs *r) { return run(r, decide); }

PLY_ENTRY(psion_ply_evaluate, deeper)                     /* 1633 */
PLY_ENTRY(psion_ply_quiescence, quiescence)               /* 1821 */
PLY_ENTRY(psion_ply_quiescence_checks, quiescence_checks) /* 186D */
PLY_ENTRY(psion_ply_margin_5, margin_5)                   /* 1895 */
PLY_ENTRY(psion_ply_margin_8, margin_8)                   /* 18DA */
PLY_ENTRY(psion_ply_margin_23, margin_23)                 /* 18FC */
PLY_ENTRY(psion_ply_margin_44, margin_44)                 /* 1919 */
PLY_ENTRY(psion_ply_margin_96, margin_96)                 /* 1934 */

/* The routines at their entry + 3, the evaluation done (the search calls
 * them so at 155B): the address's routine, or 0 if it is not one of
 * these. */
uint32_t (*psion_ply_after_evaluation(uint16_t at))(struct psion_regs *)
{
    switch (at) {
    case 0x1636: return psion_ply_evaluate_evaluated;
    case 0x1824: return psion_ply_quiescence_evaluated;
    case 0x1870: return psion_ply_quiescence_checks_evaluated;
    case 0x1898: return psion_ply_margin_5_evaluated;
    case 0x18DD: return psion_ply_margin_8_evaluated;
    case 0x18FF: return psion_ply_margin_23_evaluated;
    case 0x191C: return psion_ply_margin_44_evaluated;
    case 0x1937: return psion_ply_margin_96_evaluated;
    }
    return 0;
}
