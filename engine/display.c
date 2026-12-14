/* What Lang's engine shows (Psion Chess 2.13, 0259:0416..0BC8 and
 * 0C26..0CCA), rewritten by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The drawing is Psion's compiled code, which Lang's routines call
 * through the stubs at 3510..361A: in the port the adapter's host
 * functions, which do nothing but for the messages (35C0, the number in
 * AL: the adapter follows the game's state through them). So of these
 * routines only what they keep in memory remains, and the messages:
 *
 *   0416  the board shown (713F kept: 0, or FFh after the drawing)
 *   043E  the line found, for the analysis display: the score at 7150,
 *         the line (70A2..70B1) at 7152 (0453 shows it, when the
 *         analysis display 7259 is on: not supported)
 *   0494  the text line cleared (039B, 40h spaces), also the line at 7152
 *   0499  the same, the line kept
 *   04BA  a message in the text line
 *   04CD  the status line: YOUR MOVE, THINKING, set-up mode, ILLEGAL
 *         POSITION, the end of the game
 *   0974  Psion thinks (7136, 7138 cleared)
 *   0987  a move typed: the move's from-square no longer chosen (7144),
 *         and the default time per move (7266) moved towards the time
 *         the user took (5A7C)
 *   0AEF  the line found, during the search
 *   0B01  a message (0C)
 *   0BC3  no from-square chosen (7144)
 *   0C26  a move played: the game's board (5A00) from the search board
 *         (or, while Psion ponders, from 7C38), and shown
 *
 * The others (0907, 0981, 09AA, 09C2, 09C6, 09CA, 09D0, 0AFE, 04C7,
 * 0D6C, the moves' animation 0C80) only draw, and are gone.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* A message (35C0, the number in AL). */
static void message(uint8_t m)
{
    struct psion_regs t = {0};
    t.ax = m;
    psion_host_call(0x35C0, &t);
}

void show_board(void)
{
    if (VARS->clock_on) {
        VARS->clock_on = 0;
        VARS->clock_on = 0xFF;
    }
    set_mem8(0x0357, 0);
}

void show_line(uint16_t score)
{
    if (!GAME->level)
        return;
    VARS->shown_score = (uint16_t)(score);
    for (unsigned k = 0; k < 8; k++)
        VARS->shown_line[k] = LINE(2)[k];  /* the root's line (70A2) */
    line_shown();
    if (GAME->analysis && VARS->shown_score && VARS->shown_line[0])
        psion_fault(0x046C, "the analysis display is not supported");
}

void show_search_line(void)
{
    if (STATE->own_search & 0x80)
        show_line(bound16(0x704E));
}

static void clear_text_line(void)
{
    for (unsigned k = 0; k < 0x40; k++)
        set_mem8((uint16_t)(0x039B + k), ' ');
    set_mem8(0x71A3, 0);
}

void clear_text(void)
{
    clear_text_line();
}

void clear_line(void)
{
    VARS->shown_line[0] = 0;
    clear_text_line();
}

void show_message(uint8_t m)
{
    set_mem8(0x71A3, 3);
    message(m);
}

void show_status(void)
{
    uint8_t mode = STATE->mode;
    if (mode == 0) {
        if (STATE->own_search & 0x80) {
            message(1);                 /* THINKING */
            clear_text();
        } else if (VARS->replay & 0x80) {
            message(7);
            clear_text();
        } else {
            message(0);                 /* YOUR MOVE */
        }
        return;
    }
    if (!(mode & 0x80)) {
        /* Set-up mode: SET-UP POSITION WHITE or BLACK; 1, ILLEGAL
         * POSITION. */
        message(COUNTS->style & 0x80 ? 6 : 5);
        if (mode == 1)
            show_message(8);
        return;
    }
    if (VARS->replay & 0x80) {
        message(7);
        clear_text();
        return;
    }
    /* The end of the game: FFh a draw, 80h/82h checkmate, 81h/83h
     * stalemate. */
    uint8_t next = (uint8_t)(mode + 1);
    message(next == 0 ? 4 : (next & 1) ? 2 : 3);
    clear_line();
}

void show_message_0C(void)
{
    message(0x0C);
}

void show_thinking(void)
{
    VARS->unused_7136 = 0;
    VARS->unused_7138 = 0;
    show_status();
}

void unselect(void)
{
    VARS->chosen = 0;
}

void move_typed(void)
{
    unselect();
    uint16_t t = GAME->time_default;
    uint16_t a = (uint16_t)((uint16_t)(t << 3) - t + STATE->search_time);
    a >>= 3;
    GAME->time_default = (uint16_t)(a ? a : 1);
}

void record_move(uint16_t entry, uint16_t move)
{
#ifdef PSION_TRACE
    {
        struct psion_regs t = {0};
        t.dx = move;
        t.si = entry;
        psion_trace(0x0C26, &t);
    }
#endif
    (void)entry;
    (void)move;
    uint8_t m = STATE->own_search;
    if (m && !(m & 0x80)) {
        for (unsigned k = 0; k < 0x40; k += 2)
            set_mem16((uint16_t)(0x5A00 + k), mem16((uint16_t)(0x7C38 + k)));
    } else {
        struct psion_regs t = {0};
        psion_copy_board_5A00(&t);
    }
    show_board();
}
