/* Richard Lang's time per move and the steps of the iterative deepening
 * (Psion Chess 2.13, 0259:0E84..0F45 and 0F46..0FFC), rewritten by hand
 * from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   0E84  the time used so far by the level's schedule: 7268 = the
 *         level's time per move (the table at 0417, by the level at
 *         725A; 7263) times the moves played less two
 *   0EB1  the time for this move: the moves to the next time control
 *         (by tens), the time left for them, and from it the normal
 *         time (5A78) and the most (5A7A); three quarters of the normal
 *         time for the last move before the control and for a
 *         recapture. With a level of its own (725A negative) none.
 *   0F46  the step of the next iteration (5A67, from the table at
 *         0408 into 714C) from the time used so far (5A7C, 713C)
 *         against the time for the move; 0 to stop
 *   0FD8  the window of the next iteration (704C, 704E, 713A): around
 *         the last score, or open
 *
 * 0E84 is called from lifted code too (the game loop), and keeps the
 * registers and flags of Lang's code (the flags of mul and div are those
 * of the lifter: mul sets ZF (by AX) and CF (by DX), div none); it is
 * checked call by call (make handcheck). The other three are readable C,
 * called from the hand-written driver only: they have the same effects
 * on memory as Lang's code, but not on the registers (make handdiff,
 * make validate).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

#define RB(a) psion_rb((uint16_t)(a))
#define RW(a) psion_rw((uint16_t)(a))
#define WB(a, v) psion_wb((uint16_t)(a), (uint8_t)(v))
#define WW(a, v) psion_ww((uint16_t)(a), (uint16_t)(v))

#define EVEN(x) (psion_parity[(uint8_t)(x)])

static uint8_t lo(uint16_t x) { return (uint8_t)x; }
static void set_lo(uint16_t *x, uint8_t v) { *x = (uint16_t)((*x & 0xFF00) | v); }

static void swap(uint16_t *a, uint16_t *b)
{
    uint16_t t = *a;
    *a = *b;
    *b = t;
}

/* The flags of results (CF as given). */
static void flags8(struct psion_regs *r, uint8_t res, int cf)
{
    r->cf = (uint8_t)cf;
    r->zf = res == 0;
    r->sf = res >> 7;
    r->pf = EVEN(res);
}

static void flags16(struct psion_regs *r, uint16_t res, int cf)
{
    r->cf = (uint8_t)cf;
    r->zf = res == 0;
    r->sf = (uint8_t)(res >> 15);
    r->pf = EVEN(res);
}

/* mul with a word: DX:AX = AX * v */
static void mul16(struct psion_regs *r, uint16_t v)
{
    uint32_t t = (uint32_t)r->ax * v;
    r->ax = (uint16_t)t;
    r->dx = (uint16_t)(t >> 16);
    r->zf = r->ax == 0;
    r->cf = r->dx != 0;
}

static uint16_t shr16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a >> 1), a & 1);
    return (uint16_t)(a >> 1);
}

static uint16_t dec16(struct psion_regs *r, uint16_t a)
{
    flags16(r, (uint16_t)(a - 1), r->cf);
    return (uint16_t)(a - 1);
}

/* 0E84 */
uint32_t psion_time_used(struct psion_regs *r)
{
    uint8_t level = GAME->level;
    set_lo(&r->ax, level);
    flags8(r, level, 0);
    if (!(level & 0x80)) {
        r->ax = level;                          /* cbw */
        r->bx = 0x0417;
        set_lo(&r->ax, data8((uint16_t)(r->bx + lo(r->ax))));  /* xlat */
        GAME->level_time = (uint8_t)(lo(r->ax));
        GAME->time_default = 0x000F;
        swap(&r->bx, &r->ax);
        r->ax = shr16(r, GAME->ply);
        r->ax = dec16(r, r->ax);
        r->ax = dec16(r, r->ax);
        if (!r->sf) {
            mul16(r, r->bx);
            GAME->time_used = (uint16_t)(r->ax);
            return HAND_RET;
        }
    }
    r->ax = 0;
    flags16(r, 0, 0);
    GAME->time_used = (uint16_t)(r->ax);
    return HAND_RET;
}

/* --- Readable C (functional: the same memory effects as Lang's code;
 *     the registers and flags it leaves are not kept). --- */

/* 0E84's effect: the time the level's schedule says has been used (7268):
 * the level's time per move times the moves played less two, or 0. */
static void schedule_time_used(void)
{
    uint8_t level = GAME->level;
    uint16_t used = 0;
    if (!(level & 0x80)) {
        uint8_t per_move = data8((uint16_t)(V_LEVEL_TIMES + level));
        GAME->level_time = (uint8_t)(per_move);
        GAME->time_default = 0x000F;
        int16_t moves = (int16_t)((GAME->ply >> 1) - 2);
        if (moves >= 0)
            used = (uint16_t)(per_move * (uint16_t)moves);
    }
    GAME->time_used = (uint16_t)(used);
}

/* 0EB1: the time for this move (5A78, the normal time, and 5A7A, the
 * most), in Psion's seconds, by the level's schedule. The time control
 * is every 10 moves from move 20 on; the time left for the moves up to
 * it, by the level's time per move less what the schedule has used,
 * gives the normal time per move. first is the entry of the move the
 * search will try first (for the recapture rule). */
void psion_time_for_move(uint16_t first)
{
    set_iteration(0);
    uint8_t level = GAME->level;
    if (level & 0x80)
        return;                         /* a level of its own */
    uint16_t moves_played = GAME->ply >> 1;
    uint16_t per_move, control, to_go, left;
    for (;;) {
        per_move = data8((uint16_t)(V_LEVEL_TIMES + level));
        if (per_move == 0)
            per_move = GAME->time_default;
        control = 20;
        while (control <= moves_played)
            control += 10;
        to_go = (uint16_t)(control - moves_played);
        left = (uint16_t)(per_move * control - GAME->time_used);
        if (!(left & 0x8000))
            break;
        /* Behind the schedule: count it again. */
        schedule_time_used();
        level = GAME->level;
        moves_played = GAME->ply >> 1;
    }
    /* The normal time: the time left over the moves to go; a quarter less
     * if that is no more than the level's time per move; at most twice
     * the level's time per move. */
    uint16_t normal = (uint16_t)(left / to_go);
    if (normal <= per_move)
        normal = (uint16_t)(normal - (normal >> 2));
    uint16_t uncapped = normal;
    uint16_t cap = (uint16_t)(2 * per_move);
    if (normal > cap)
        normal = cap;
    set_time_normal(normal);
    /* The most: the uncapped normal time times (the moves to go + 3) / 4,
     * at most three times the normal time; plus one. */
    uint16_t most = (uint16_t)((uint16_t)(uncapped * (uint16_t)(to_go + 3)) >> 2);
    uint16_t most_cap = (uint16_t)(3 * normal);
    if (most > most_cap)
        most = most_cap;
    set_time_most((uint16_t)(most + 1));
    /* Three quarters of the normal time (plus one) for the last move
     * before the control, and for a recapture: the move tried first a
     * capture on the square of the opponent's last move, which was not a
     * capture. */
    int last_before_control = to_go == 1;
    if (!last_before_control) {
        uint8_t m = ENTRY(first)->to;
        int recapture = (m & 1) && !(ENTRY(first - 4)->to & 1) && var8(V_LAST_MOVE) == m;
        if (!recapture)
            return;
    }
    normal = STATE->time_normal;
    set_time_normal((uint16_t)(normal - (normal >> 2) + 1));
}

/* 0F46: the step of the next iteration (5A67), from the time used so far
 * against the normal time. Returns 0 to stop searching. The step sets the
 * depth budget (714C) by the table at 0408; the score the iteration
 * starts from (5A76) is the root's last. */
int psion_next_iteration(void)
{
    uint8_t step = STATE->step;
    uint8_t level = GAME->level;
    uint8_t next;
    if (level & 0x80) {
        /* A level of its own: one iteration, its step the level. */
        if (step != 0)
            return 0;
        next = level;
    } else if (step == 0) {
        /* The first iteration: step 3, or 5 from the level 2 on (but not
         * at the level Infinite, 0Dh). */
        next = (level == 0x0D || level < 2) ? 3 : 5;
    } else {
        uint8_t add = 4;
        if (level != 0x0D) {
            uint16_t used = (uint16_t)(STATE->search_time + VARS->pondered);
            uint16_t half = STATE->time_normal >> 1;
            if (used >= half) {
                /* Half the normal time used: stop, unless the adapter's
                 * search says go on (then a step of 2, noted in 5A6C). */
                if (STATE->own_search & 0x80)
                    return 0;
                add = 2;
                STATE->step_go_on = 2;
            } else {
                /* Steps of 2 with more than 3/16 of the normal time used,
                 * of 4 with less than 3/32, else of 2 after step 9. */
                uint16_t c = (uint16_t)((half >> 3) + (half >> 4));
                if (used >= c)
                    add = 2;
                else if (used >= (c >> 1) && step == 9)
                    add = 2;
            }
        }
        next = (uint8_t)(step + add);
        if (next >= 0x1B)
            next = 0x1B;
    }
    set_iteration(next);
    VARS->budget = (uint8_t)(data8((uint16_t)(V_STEP_DEPTH + ((next >> 1) & 0x0F))));
    STATE->last_score = (uint16_t)(bound16(V_SCORE));
    return 1;
}

/* 0FD8: the window of the next iteration: around the last score (20 on
 * each side; scores are biased by 8000h), or open in the iterations of
 * the even steps. */
void psion_iteration_window(void)
{
    if (STATE->step & 0x03) {
        uint16_t score = bound16(V_SCORE);
        set_window_high((uint16_t)-(uint16_t)(score + 0x14));
        uint16_t low = (uint16_t)(score - 0x14);
        set_window_low(low);
        set_bound16(V_SCORE, low);
    } else {
        set_window_high(0);
        set_window_low(0xF000);
        set_bound16(V_SCORE, 0xF000);
    }
}
