/* Playing games with the engine (see game.h and docs/harness.md).
 * Written for this project.
 *
 * Everything here runs Lang's own game loop (23B5..2640): the adapter
 * only enters it at the places where Psion acts on a key or a move,
 * and takes over again at its stop points:
 *
 *   2597  the input loop: Psion waits for a key or a move
 *   244A  the call of the search for Psion's own move
 *
 * A key is given as Psion's dispatcher (25B0..25D2) would: the key in
 * AL and its handler (from the key table at 0682) in BX, from 25D2
 * (call bx). A move is given as the move input would: DI pointing at
 * the move in the list of legal moves (top at 7C32), from 2606.
 */
#include <stdio.h>
#include <string.h>
#include "../engine/psion_engine.h"
#include "game.h"
#include "host.h"
#include "psionfiles.h"

struct psion_regs game_regs;
unsigned long game_makes;
void (*game_debug_hook)(uint16_t addr, const struct psion_regs *r);

/* Key handlers, from the key table at 0682 (key letter, handler). */
#define KEY_C 0x273B   /* Psion moves for the side to move */
#define KEY_2 0x2706   /* two-player mode */
#define KEY_E 0x036F   /* easy mode (no pondering) on/off */
#define KEY_L 0x0378   /* next level */
#define KEY_T 0x278D   /* take back a move */

#define MEM_LEVEL 0x725A
#define MEM_TWO_PLAYER 0x7262
#define MEM_EASY 0x725E
#define LEVEL_INFINITE 0x0D
#define MOVE_LIST 0x7C32

static uint16_t run(uint16_t entry, uint32_t stops)
{
    return psion_engine_run(entry, stops, &game_regs);
}

/* Presses a key at the input loop; returns the next stop. */
static uint16_t press(uint8_t key, uint16_t handler)
{
    game_regs.ax = (uint16_t)((game_regs.ax & 0xFF00) | key);
    game_regs.bx = handler;
    return run(0x25D2, PSION_STOP_2597 | PSION_STOP_244A);
}

int game_new(void)
{
    if (!psion_load_memory())
        return 0;
    memset(&game_regs, 0, sizeof game_regs);
    /* SP and BP as start-up leaves them at 0368. */
    game_regs.sp = 0x988A;
    game_regs.bp = 0x988C;
    if (run(0x23B5, PSION_STOP_2597) != 0x2597)
        return 0;
    if (press('E', KEY_E) != 0x2597 || press('2', KEY_2) != 0x2597)
        return 0;
    while (psion_mem[MEM_LEVEL] != LEVEL_INFINITE)
        if (press('L', KEY_L) != 0x2597)
            return 0;
    return 1;
}

static int square(const char *s)
{
    if (s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8')
        return -1;
    return (('8' - s[1]) * 16 + (s[0] - 'a')) * 2;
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
    if (psion_mem[MEM_TWO_PLAYER] != 0x80 && press('2', KEY_2) != 0x2597)
        return 0;
    uint16_t want = (uint16_t)(to | from << 8);
    for (uint16_t a = MOVE_LIST - 4; ; a -= 4) {
        uint16_t m = psion_rw(a);
        if ((m & 0xEEEE) == 0)
            return 0;
        if ((m & 0xEEEE) != want)
            continue;
        /* A promotion: the piece in bits 11 of the from-square (00
         * queen, 10 bishop, 01 rook, 11 knight; see make at 1D01). */
        switch (uci[4]) {
        case 'b': m = (uint16_t)((m & ~0x1100) | 0x1000); break;
        case 'r': m = (uint16_t)((m & ~0x1100) | 0x0100); break;
        case 'n': m = (uint16_t)(m | 0x1100); break;
        case 'q': m = (uint16_t)(m & ~0x1100); break;
        }
        psion_ww(a, m);
        game_regs.di = a;
        return run(0x2606, PSION_STOP_2597 | PSION_STOP_244A) == 0x2597;
    }
}

int game_takeback(void)
{
    return press('T', KEY_T) == 0x2597;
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
            psion_mem[MEM_TWO_PLAYER] = 0;
            psion_mem[0x5A6D] = 1;
        }
    } else if (addr == 0x0C26) {
        played = r->dx;
    } else if (game_debug_hook) {
        game_debug_hook(addr, r);
    }
}

int game_go_begin(void)
{
    return press('C', KEY_C) == 0x244A;
}

int game_go(const struct game_stop *stop, char *move)
{
    move[0] = 0;
    return game_go_begin() && game_go_search(stop) && game_go_end(move);
}

static uint8_t root_board[0x100];   /* the search board at 244A */

int game_go_search(const struct game_stop *stop)
{
    memcpy(root_board, psion_mem + 0x5B00, sizeof root_board);
    cur_stop = stop;
    stopped = 0;
    played = 0;   /* also set by user moves (0C26): from here on Psion's */
    game_makes = 0;
    searching = 1;
    host_polls = 0;
    host_poll_hook = poll_hook;
    host_trace_hook = trace_hook;
    uint16_t at = run(0x244A, PSION_STOP_244D);
    host_poll_hook = NULL;
    cur_stop = NULL;
    searching = 0;
    return at == 0x244D;
}

int game_go_end(char *move)
{
    move[0] = 0;
    /* Psion plays its move (2451..2471) and goes back to the input loop. */
    if (run(0x244D, PSION_STOP_2597) != 0x2597)
        return 0;
    if (played) {
        int from = (played >> 8) & 0xEE, to = played & 0xEE;
        square_name(from, move);
        square_name(to, move + 2);
        move[4] = 0;
        /* A pawn (code 2C, +80 for Black) reaching the last rank. */
        if ((root_board[from] & 0x7F) == 0x2C && (to < 0x20 || to >= 0xE0)) {
            static const char promo[] = "qrbn";
            move[4] = promo[((played >> 8) & 1) | ((played >> 11) & 2)];
            move[5] = 0;
        }
    }
    return 1;
}
