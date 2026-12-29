/* Richard Lang's time per move and the steps of the iterative deepening
 * (Psion Chess 2.13).
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * - time_used(): the time used so far by the level's schedule: its time per
 *   move times the moves played less two;
 * - psion_time_for_move(): the time for this move, the normal time and the
 *   most;
 * - psion_next_iteration(): the step of the next iteration, from the time
 *   used so far against the time for the move;
 * - psion_iteration_window(): the window of the next iteration, around the
 *   last score, or open.
 */
#include "psion_engine.h"
#include "search.h"
#include "schedule.h"
#include "vars_engine.h"

/* The time the level's schedule says has been used: the level's time per move
 * times the moves played less two, or 0. */
void time_used(struct psion_searcher *sr)
{
    uint8_t level = GAME(sr)->level;
    uint16_t used = 0;
    if (!(level & 0x80)) {
        uint8_t per_move = data_search[DATA_LEVEL_TIMES + level];
        GAME(sr)->time_default = 0x000F;
        int16_t moves = (int16_t)((GAME(sr)->ply >> 1) - 2);
        if (moves >= 0)
            used = (uint16_t)(per_move * (uint16_t)moves);
    }
    GAME(sr)->time_used = (uint16_t)(used);
    sr->used_unknown = 1;               /* the same for the schedule in ms */
}

/* psion_game_time_per_move(): the normal time and the most as Lang's
 * schedule computes them, in ms and 32 bits. Not Psion's. */
static void schedule_ms(struct psion_engine *eng, uint32_t *normal_ms, uint32_t *most_ms)
{
    struct psion_searcher *sr = PSION_SEARCH(eng);
    uint32_t per_move = sr->per_move_ms;
    uint32_t moves_played = GAME(eng)->ply >> 1;
    if (sr->used_unknown) {
        sr->used_ms = moves_played >= 2 ? per_move * (moves_played - 2) : 0;
        sr->used_unknown = 0;
    }
    uint32_t control = 20;
    while (control <= moves_played)
        control += 10;
    uint32_t to_go = control - moves_played;
    if (sr->used_ms > per_move * control)   /* behind the schedule */
        sr->used_ms = moves_played >= 2 ? per_move * (moves_played - 2) : 0;
    uint32_t left = per_move * control - sr->used_ms;
    uint32_t normal = left / to_go;
    if (normal <= per_move)
        normal -= normal >> 2;
    uint32_t uncapped = normal;
    if (normal > 2 * per_move)
        normal = 2 * per_move;
    uint32_t most = uncapped * (to_go + 3) / 4;
    if (most > 3 * normal)
        most = 3 * normal;
    *normal_ms = normal;
    *most_ms = most + 1;
}

/* The time for this move (the normal time, and the most), in Psion's seconds,
 * by the level's schedule. The time control is every 10 moves from move 20
 * on; the time left for the moves up to it, by the level's time per move less
 * what the schedule has used, gives the normal time per move. With a level of
 * its own none. first is the entry of the move the search will try first (for
 * the recapture rule). */
void psion_time_for_move(struct psion_engine *eng, uint16_t first)
{
    STATE(eng)->step = 0;
    uint8_t level = GAME(eng)->level;
    if (level & 0x80)
        return;                         /* a level of its own */
    uint16_t moves_played = GAME(eng)->ply >> 1;
    uint16_t per_move, control, to_go, left;
    if (eng->sr.per_move_ms) {
        uint32_t normal_ms, most_ms;
        schedule_ms(eng, &normal_ms, &most_ms);
        STATE(eng)->time_normal = normal_ms;
        STATE(eng)->time_most = most_ms;
        control = 20;
        while (control <= moves_played)
            control += 10;
        to_go = (uint16_t)(control - moves_played);
        goto adjust;
    }
    for (;;) {
        per_move = data_search[DATA_LEVEL_TIMES + level];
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
    STATE(eng)->time_normal = level_ms(normal);
    /* The most: the uncapped normal time times (the moves to go + 3) / 4,
     * at most three times the normal time; plus one. */
    uint16_t most = (uint16_t)((uint16_t)(uncapped * (uint16_t)(to_go + 3)) >> 2);
    uint16_t most_cap = (uint16_t)(3 * normal);
    if (most > most_cap)
        most = most_cap;
    STATE(eng)->time_most = level_ms((uint16_t)(most + 1));
    /* The caller's times instead (psion_game_time_given()). */
    if (eng->sr.given_normal != 0) {
        STATE(eng)->time_normal = eng->sr.given_normal;
        STATE(eng)->time_most = eng->sr.given_most;
    }
    /* Three quarters of the normal time (plus one) for the last move
     * before the control, and for a recapture: the move tried first a
     * capture on the square of the opponent's last move, which was not a
     * capture. */
adjust:;
    int last_before_control = to_go == 1;
    if (!last_before_control) {
        uint8_t m = ENTRY(eng, first)->to;
        int recapture = (m & 1) && !(ENTRY(eng, first - 4)->to & 1) && (uint8_t)emove(&STATE(eng)->last) == m;
        if (!recapture)
            return;
    }
    uint32_t n = STATE(eng)->time_normal;
    STATE(eng)->time_normal = n - (n >> 2) + level_ms(1);
}

/* The step of the next iteration, from the time used so far against the
 * normal time. Returns 0 to stop searching. The step sets the depth budget;
 * the score the iteration starts from is the root's last. */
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
            uint32_t used = STATE(eng)->search_time + VARS(eng)->pondered;
            uint32_t half = STATE(eng)->time_normal >> 1;
            if (used >= half) {
                /* Half the normal time used: stop, in Psion's own search
                 * (else a step of 2). */
                if (STATE(eng)->own_search & 0x80)
                    return 0;
                add = 2;
            } else {
                /* Steps of 2 with more than 3/16 of the normal time used,
                 * of 4 with less than 3/32, else of 2 after step 9. */
                uint32_t c = (half >> 3) + (half >> 4);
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
    STATE(eng)->step = next;
    VARS(eng)->budget = (uint8_t)(data_search[DATA_STEP_BUDGET + ((next >> 1) & 0x0F)]);
    STATE(eng)->last_score = (uint16_t)(SCORE(eng));
    return 1;
}

/* The window of the next iteration: around the last score (20 on
 * each side; scores are biased by 8000h), or open in the iterations of
 * the even steps. */
void psion_iteration_window(struct psion_engine *eng)
{
    if (STATE(eng)->step & 0x03) {
        uint16_t score = SCORE(eng);
        BOUND(eng, 2) = (uint16_t)-(uint16_t)(score + 0x14);
        uint16_t low = (uint16_t)(score - 0x14);
        VARS(eng)->window_low = low;
        SCORE(eng) = low;
    } else {
        BOUND(eng, 2) = 0;
        VARS(eng)->window_low = 0xF000;
        SCORE(eng) = 0xF000;
    }
}
