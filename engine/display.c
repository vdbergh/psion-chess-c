/* What Lang's engine shows (Psion Chess 2.13, 0259:0416..0BC8 and
 * 0C26..0CCA), rewritten by hand from the lifted code (tools/lift.py).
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
#include "board.h"
#include "search.h"
#include "game.h"
#include "vars_engine.h"

/* A message (35C0, the number in AL). */
static void message(uint8_t m)
{
    psion_host_message(m);
}

void show_board(struct psion_engine *eng)
{
    if (VARS(eng)->clock_on) {
        VARS(eng)->clock_on = 0;
        VARS(eng)->clock_on = 0xFF;
    }
    DISPLAY(eng)->redraw = 0;
}

static void show_line(struct psion_engine *eng, uint16_t score)
{
    if (!GAME(eng)->level)
        return;
    VARS(eng)->shown_score = (uint16_t)(score);
    for (unsigned k = 0; k < 8; k++)
        VARS(eng)->shown_line[k] = LINE(eng, 2)[k];  /* the root's line (70A2) */
    line_shown(PSION_SEARCH(eng));
    if (LOOPV(eng)->analysis && VARS(eng)->shown_score && VARS(eng)->shown_line[0])
        psion_fault(0x046C, "the analysis display is not supported");
}

void show_search_line(struct psion_engine *eng)
{
    if (STATE(eng)->own_search & 0x80)
        show_line(eng, SCORE(eng));
}

static void clear_text_line(struct psion_engine *eng)
{
    memset(psion_text(eng), ' ', 0x40);
    psion_text_in_use(eng) = 0;
}

void clear_text(struct psion_engine *eng)
{
    clear_text_line(eng);
}

void clear_line(struct psion_engine *eng)
{
    VARS(eng)->shown_line[0] = 0;
    clear_text_line(eng);
}

void show_message(struct psion_engine *eng, uint8_t m)
{
    psion_text_in_use(eng) = 3;
    message(m);
}

void show_status(struct psion_engine *eng)
{
    uint8_t mode = LOOPV(eng)->mode;
    if (mode == 0) {
        if (STATE(eng)->own_search & 0x80) {
            message(1);                 /* THINKING */
            clear_text(eng);
        } else if (VARS(eng)->replay & 0x80) {
            message(7);
            clear_text(eng);
        } else {
            message(0);                 /* YOUR MOVE */
        }
        return;
    }
    if (!(mode & 0x80)) {
        /* Set-up mode: SET-UP POSITION WHITE or BLACK; 1, ILLEGAL
         * POSITION. */
        message(COUNTS(eng)->style & 0x80 ? 6 : 5);
        if (mode == 1)
            show_message(eng, 8);
        return;
    }
    if (VARS(eng)->replay & 0x80) {
        message(7);
        clear_text(eng);
        return;
    }
    /* The end of the game: FFh a draw, 80h/82h checkmate, 81h/83h
     * stalemate. */
    uint8_t next = (uint8_t)(mode + 1);
    message(next == 0 ? 4 : (next & 1) ? 2 : 3);
    clear_line(eng);
}

void show_message_0C(void)
{
    message(0x0C);
}

void show_thinking(struct psion_engine *eng)
{
    VARS(eng)->unused_7136 = 0;
    VARS(eng)->unused_7138 = 0;
    show_status(eng);
}

void unselect(struct psion_searcher *sr)
{
    VARS(sr)->chosen = 0;
}

void move_typed(struct psion_searcher *sr)
{
    unselect(sr);
    uint16_t t = GAME(sr)->time_default;
    uint16_t a = (uint16_t)((uint16_t)(t << 3) - t + STATE(sr)->search_time);
    a >>= 3;
    GAME(sr)->time_default = (uint16_t)(a ? a : 1);
}

void record_move(struct psion_engine *eng, uint16_t entry, uint16_t move)
{
#ifdef PSION_TRACE
    psion_trace_move(move);
#endif
    (void)entry;
    (void)move;
    uint8_t m = STATE(eng)->own_search;
    if (m && !(m & 0x80)) {
        for (int k = 0; k < 0x40; k++)
            GAME_BOARD(eng, k) = ml8(PSION_SEARCH(eng), (uint16_t)(USER_BOARD + k));
    } else {
        copy_board(PSION_POS(eng), psion_o_game_board(eng));
    }
    show_board(eng);
}
