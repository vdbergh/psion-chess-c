/* Small helpers of Richard Lang's search (Psion Chess 2.13, 0259:0D49..
 * 0D8B and 28D2..2973), rewritten by hand from the lifted
 * code (tools/lift.py).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   0D80  a square of the word board (5B00, 0x88, two bytes a square)
 *         as 0..63: AL = (AL/2 & 7) + (AL/4 & 38h)
 *   0D74  the other way round: AL = (2*AL & 0Eh) + (4*AL & E0h)
 *   0D49  clear the square AL (of the word board) in the copy at 5A00
 *   28D2  one ply deeper: the move at SI (two words) to 5A6E, the side
 *         to move (5A72) changed, the ply (7260) counted, and the next
 *         entry of the per-ply flags (7264); 5A73 counts the plies
 *         since the last one with any of the flags 1111h
 *   28FC  the tables at 6800, 6900 (the square's rank and file
 *         properties, from the table at 06EC) and 6D00 (whether a byte
 *         is a square of the 0x88 board)
 *   2937  the start of a search: the ply and the side to move saved
 *         (7256, 7258), the per-ply flags reset, and the board copied
 *         to 7216
 *   2953  the board copied to 5A00
 *   2956  the board copied (64 bytes, rank by rank)
 *
 * Readable C with the effects on memory of Lang's code, for the game
 * loop. (Until phase 8 these kept Lang's registers and were checked call
 * by call against the lifted code.)
 */
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "eval.h"
#include "search.h"
#include "game.h"
#include "vars_engine.h"

/* 0D80: a square of the word board (Lang's byte) as 0..63. */
int square_index(uint8_t sq)
{
    return ((sq >> 1) & 7) + ((sq >> 2) & 0x38);
}

/* 0D74: 0..63 as a square of the word board. */
uint8_t index_square(uint8_t i)
{
    return (uint8_t)(((2 * i) & 0x0E) + ((4 * i) & 0xE0));
}

/* 0D49: the square cleared in the game's board (5A00). */
void game_board_clear(struct psion_engine *eng, uint8_t sq)
{
    GAME_BOARD(eng, square_index(sq)) = 0;
}

/* 28D2: one ply deeper after the move at `entry` (see above). Returns the
 * history's new end (7264). */
uint16_t next_ply(struct psion_searcher *sr, uint16_t entry)
{
    uint16_t info = entry_info(sr, entry);
    set_emove(&STATE(sr)->last, entry_move(sr, entry));
    STATE(sr)->last.target = (uint8_t)info;
    STATE(sr)->last.flags = (uint8_t)(info >> 8);
    PSTATE(sr)->side = (uint8_t)(PSTATE(sr)->side ^ 0x80);
    GAME(sr)->ply = (uint16_t)(GAME(sr)->ply + 1);
    PSTATE(sr)->reversible = (uint8_t)(PSTATE(sr)->reversible + 1);
    uint16_t end = GAME(sr)->history_end;
    if (HIST(sr, end) & 0x1111)
        PSTATE(sr)->reversible = 0;
    end = (uint16_t)(end + 1);
    GAME(sr)->history_end = end;
    return end;
}

/* 28FC (see above). */
void square_tables(struct psion_position *pos)
{
    for (unsigned n = 0;; ) {
        /* 2923 */
        uint8_t bl = (uint8_t)n;
        set_eval8(pos, (uint16_t)(0x6D00 + n), (uint8_t)~((uint8_t)(bl << 1) | bl | (uint8_t)(bl >> 1)));
        n++;
        if (n == 0x100)
            return;
        bl = (uint8_t)n;
        /* 2904 */
        uint16_t si = 0x06EC;
        if ((bl & 0xC0) == 0xC0)
            si = (uint16_t)(si + 3);
        while (!(data8(si) & bl))
            si = (uint16_t)(si + 3);
        set_eval8(pos, (uint16_t)(0x6900 + bl), (uint8_t)(bl - data8((uint16_t)(si + 1))));
        set_eval8(pos, (uint16_t)(0x6800 + bl), data8((uint16_t)(si + 2)));
    }
}

/* 2956: the board's pieces, rank by rank (64 bytes), to dst. */
void copy_board(struct psion_position *pos, uint8_t *dst)
{
    for (int row = 0; row < 8; row++)
        for (int file = 0; file < 8; file++)
            *dst++ = CELL(pos, row * 0x20 + file * 2).piece;
}

/* 2937 (see above). */
void search_start(struct psion_engine *eng)
{
    GAME(eng)->start_ply = (uint16_t)(GAME(eng)->ply);
    GAME(eng)->start_side = (uint8_t)(PSTATE(eng)->side);
    HIST(eng, HISTORY_FIRST - 1) = 0xFFFF;   /* the start mark */
    GAME(eng)->history_end = HISTORY_FIRST;
    copy_board(PSION_POS(eng), psion_o_start_position(eng));
}
