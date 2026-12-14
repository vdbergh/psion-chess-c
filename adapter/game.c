/* Playing games with the engine (see game.h and docs/harness.md).
 * Written for this project.
 *
 * Lang's game loop is the engine's (engine/game.c): this gives it the
 * commands psion-uci types (as uci.cpp does), and stops the searches as
 * the caller decides.
 */
#include <stdio.h>
#include <string.h>
#include "../engine/psion_engine.h"
#include "game.h"
#include "host.h"
#include "psionmem.h"

unsigned long game_makes;
void (*game_debug_hook)(uint16_t addr, const struct psion_regs *r);

#define LEVEL_INFINITE 0x0D

static int idle(int state)
{
    return state == PSION_GAME_INPUT || state == PSION_GAME_OVER;
}

int game_new(void)
{
    psion_load_memory();
    if (psion_game_start() != PSION_GAME_INPUT)
        return 0;
    if (!psion_game_easy_on() && psion_game_easy() != PSION_GAME_INPUT)
        return 0;
    if (psion_game_two_player() != PSION_GAME_INPUT)
        return 0;
    for (int i = 0; i < 32 && psion_game_level() != LEVEL_INFINITE; i++)
        if (psion_game_next_level() != PSION_GAME_INPUT)
            return 0;
    return psion_game_level() == LEVEL_INFINITE;
}

static int square(const char *s)
{
    if (s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8')
        return -1;
    return ('8' - s[1]) * 8 + (s[0] - 'a');
}

static void square_name(int off, char *out)
{
    off /= 2;
    out[0] = (char)('a' + off % 16);
    out[1] = (char)('8' - off / 16);
}

int game_move(const char *uci)
{
    int from = square(uci), to = uci[0] && uci[1] ? square(uci + 2) : -1;
    if (from < 0 || to < 0)
        return 0;
    if (!psion_game_two_player_on() && !idle(psion_game_two_player()))
        return 0;
    uint16_t ply = psion_game_ply();
    /* As psion-uci: F3 F3, the from-square and Enter, the to-square and
     * Enter, the piece at the promotion prompt. */
    psion_game_setup_mode();
    psion_game_setup_mode();
    psion_game_enter(from);
    psion_game_enter(to);
    if (psion_game_state() == PSION_GAME_PROMOTION)
        psion_game_promote(uci[4] ? (uint8_t)(uci[4] - 'a' + 'A') : 'Q');
    return idle(psion_game_state()) && psion_game_ply() == ply + 1;
}

int game_takeback(void)
{
    return idle(psion_game_take_back());
}

static const struct game_stop *cur_stop;
static uint16_t played;
static int stopped;
static int searching;   /* between 244A and 244D: makes are counted */

static int poll_hook(unsigned long poll, const struct psion_regs *r)
{
    /* Called at every poll, also after the stop (the callback may
     * have timed events to run), but only the first stop counts. */
    if (cur_stop && cur_stop->at_poll &&
        cur_stop->at_poll(poll, r, cur_stop->ctx) && !stopped) {
        stopped = 1;
        return 'M';
    }
    return 0;
}

static void trace_hook(uint16_t addr, const struct psion_regs *r)
{
    if (addr == 0x1C5C) {
        if (!searching)
            return;
        game_makes++;
        /* As for the polls: called at every make, the first stop counts. */
        if (cur_stop && cur_stop->at_make &&
            cur_stop->at_make(game_makes, r->dx, cur_stop->ctx) && !stopped) {
            /* As MOVE-NOW does (0662): time up, and no longer in
             * two-player mode. */
            stopped = 1;
            psion_game_move_now();
        }
    } else if (addr == 0x0C26) {
        played = r->dx;
    } else if (game_debug_hook) {
        game_debug_hook(addr, r);
    }
}

int game_go_begin(void)
{
    return psion_game_compute() == PSION_GAME_SEARCH;
}

int game_go(const struct game_stop *stop, char *move)
{
    move[0] = 0;
    return game_go_begin() && game_go_search(stop) && game_go_end(move);
}

static uint8_t root_board[8][8];    /* the pieces at 244A: [file][rank] */

int game_go_search(const struct game_stop *stop)
{
    for (int file = 0; file < 8; file++)
        for (int rank = 0; rank < 8; rank++)
            root_board[file][rank] = psion_game_square(file, rank);
    cur_stop = stop;
    stopped = 0;
    played = 0;   /* also set by user moves (0C26): from here on Psion's */
    game_makes = 0;
    searching = 1;
    host_polls = 0;
    host_poll_hook = poll_hook;
    host_trace_hook = trace_hook;
    int state = psion_game_search();
    host_poll_hook = NULL;
    cur_stop = NULL;
    searching = 0;
    return state == PSION_GAME_SEARCHED;
}

int game_go_end(char *move)
{
    move[0] = 0;
    /* Psion plays its move (2451..2471) and goes back to the input loop. */
    if (!idle(psion_game_play()))
        return 0;
    if (played) {
        int from = (played >> 8) & 0xEE, to = played & 0xEE;
        square_name(from, move);
        square_name(to, move + 2);
        move[4] = 0;
        /* A pawn (code 2C, +80 for Black) reaching the last rank. */
        uint8_t piece = root_board[(from >> 1) & 7][7 - (from >> 5)];
        if ((piece & 0x7F) == 0x2C && (to < 0x20 || to >= 0xE0)) {
            static const char promo[] = "qrbn";
            move[4] = promo[((played >> 8) & 1) | ((played >> 11) & 2)];
            move[5] = 0;
        }
    }
    return 1;
}
