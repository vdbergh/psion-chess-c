/* Richard Lang's time per move and the steps of the iterative deepening
 * (Psion Chess 2.13, 0259:0E84..0F45 and 0F46..0FFC), rewritten by hand
 * from the lifted code (tools/lift.py).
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
 * Readable C with the effects on memory of Lang's code: 0E84 for the
 * game loop (time_used()), the other three for the search's driver.
 */
#include "psion_engine.h"
#include "search.h"
#include "schedule.h"
#include "vars_engine.h"

/* 0E84's effect: the time the level's schedule says has been used (7268):
 * the level's time per move times the moves played less two, or 0. */
void time_used(struct psion_searcher *sr)
{
    uint8_t level = GAME(sr)->level;
    uint16_t used = 0;
    if (!(level & 0x80)) {
        uint8_t per_move = data8((uint16_t)(V_LEVEL_TIMES + level));
        GAME(sr)->level_time = (uint8_t)(per_move);
        GAME(sr)->time_default = 0x000F;
        int16_t moves = (int16_t)((GAME(sr)->ply >> 1) - 2);
        if (moves >= 0)
            used = (uint16_t)(per_move * (uint16_t)moves);
    }
    GAME(sr)->time_used = (uint16_t)(used);
}

/* 0EB1: the time for this move (5A78, the normal time, and 5A7A, the
 * most), in Psion's seconds, by the level's schedule. The time control
 * is every 10 moves from move 20 on; the time left for the moves up to
 * it, by the level's time per move less what the schedule has used,
 * gives the normal time per move. first is the entry of the move the
 * search will try first (for the recapture rule). */
void psion_time_for_move(struct psion_engine *eng, uint16_t first)
{
    set_iteration(PSION_SEARCH(eng), 0);
    uint8_t level = GAME(eng)->level;
    if (level & 0x80)
        return;                         /* a level of its own */
    uint16_t moves_played = GAME(eng)->ply >> 1;
    uint16_t per_move, control, to_go, left;
    for (;;) {
        per_move = data8((uint16_t)(V_LEVEL_TIMES + level));
        if (per_move == 0)
            per_move = GAME(eng)->time_default;
        control = 20;
        while (control <= moves_played)
            control += 10;
        to_go = (uint16_t)(control - moves_played);
        left = (uint16_t)(per_move * control - GAME(eng)->time_used);
        if (!(left & 0x8000))
            break;
        /* Behind the schedule: count it again. */
        time_used(PSION_SEARCH(eng));
        level = GAME(eng)->level;
        moves_played = GAME(eng)->ply >> 1;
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
    set_time_normal(PSION_SEARCH(eng), normal);
    /* The most: the uncapped normal time times (the moves to go + 3) / 4,
     * at most three times the normal time; plus one. */
    uint16_t most = (uint16_t)((uint16_t)(uncapped * (uint16_t)(to_go + 3)) >> 2);
    uint16_t most_cap = (uint16_t)(3 * normal);
    if (most > most_cap)
        most = most_cap;
    set_time_most(PSION_SEARCH(eng), (uint16_t)(most + 1));
    /* Three quarters of the normal time (plus one) for the last move
     * before the control, and for a recapture: the move tried first a
     * capture on the square of the opponent's last move, which was not a
     * capture. */
    int last_before_control = to_go == 1;
    if (!last_before_control) {
        uint8_t m = ENTRY(eng, first)->to;
        int recapture = (m & 1) && !(ENTRY(eng, first - 4)->to & 1) && (uint8_t)emove(&STATE(eng)->last) == m;
        if (!recapture)
            return;
    }
    normal = STATE(eng)->time_normal;
    set_time_normal(PSION_SEARCH(eng), (uint16_t)(normal - (normal >> 2) + 1));
}

/* 0F46: the step of the next iteration (5A67), from the time used so far
 * against the normal time. Returns 0 to stop searching. The step sets the
 * depth budget (714C) by the table at 0408; the score the iteration
 * starts from (5A76) is the root's last. */
int psion_next_iteration(struct psion_engine *eng)
{
    uint8_t step = STATE(eng)->step;
    uint8_t level = GAME(eng)->level;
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
            uint16_t used = (uint16_t)(STATE(eng)->search_time + VARS(eng)->pondered);
            uint16_t half = STATE(eng)->time_normal >> 1;
            if (used >= half) {
                /* Half the normal time used: stop, unless the adapter's
                 * search says go on (then a step of 2, noted in 5A6C). */
                if (STATE(eng)->own_search & 0x80)
                    return 0;
                add = 2;
                STATE(eng)->step_go_on = 2;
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
    set_iteration(PSION_SEARCH(eng), next);
    VARS(eng)->budget = (uint8_t)(data8((uint16_t)(V_STEP_DEPTH + ((next >> 1) & 0x0F))));
    STATE(eng)->last_score = (uint16_t)(SCORE(eng));
    return 1;
}

/* 0FD8: the window of the next iteration: around the last score (20 on
 * each side; scores are biased by 8000h), or open in the iterations of
 * the even steps. */
void psion_iteration_window(struct psion_engine *eng)
{
    if (STATE(eng)->step & 0x03) {
        uint16_t score = SCORE(eng);
        set_window_high(PSION_SEARCH(eng), (uint16_t)-(uint16_t)(score + 0x14));
        uint16_t low = (uint16_t)(score - 0x14);
        set_window_low(PSION_SEARCH(eng), low);
        SCORE(eng) = low;
    } else {
        set_window_high(PSION_SEARCH(eng), 0);
        set_window_low(PSION_SEARCH(eng), 0xF000);
        SCORE(eng) = 0xF000;
    }
}
