/* Small helpers of Richard Lang's search (Psion Chess 2.13): the squares'
 * numbering, a ply of the game, tables by a byte, copies of the board.
 * Where it is in his code: docs/porting/addresses.md.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "board.h"
#include "moves.h"
#include "eval.h"
#include "search.h"
#include "game.h"
#include "vars_engine.h"

/* A square of the word board (Lang's byte) as 0..63. */
int square_index(uint8_t sq)
{
    return ((sq >> 1) & 7) + ((sq >> 2) & 0x38);
}

/* 0..63 as a square of the word board. */
uint8_t index_square(uint8_t i)
{
    return (uint8_t)(((2 * i) & 0x0E) + ((4 * i) & 0xE0));
}

/* One ply on after the move at `entry`: the move is the last made, the side
 * to move changed, the ply counted; the plies since the last irreversible
 * move (one with any of the flags 1111h) too. Returns the history's new end. */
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

/* The exchanges' tables by an attack count (the least piece's value, the
 * count without it), and for a byte of file bits the files that are not
 * beside a file with a pawn nor on one. */
void square_tables(struct psion_position *pos)
{
    for (unsigned n = 0;; ) {
        uint8_t bl = (uint8_t)n;
        set_eval8(pos, (uint16_t)(FILES_AWAY + n), (uint8_t)~((uint8_t)(bl << 1) | bl | (uint8_t)(bl >> 1)));
        n++;
        if (n == 0x100)
            return;
        bl = (uint8_t)n;

        uint16_t si = DATA_EXCHANGES;
        if ((bl & 0xC0) == 0xC0)
            si = (uint16_t)(si + 3);
        while (!(data8(si) & bl))
            si = (uint16_t)(si + 3);
        set_eval8(pos, (uint16_t)(LEAST_OFF + bl), (uint8_t)(bl - data8((uint16_t)(si + 1))));
        set_eval8(pos, (uint16_t)(LEAST_VALUE + bl), data8((uint16_t)(si + 2)));
    }
}

/* The board's pieces, rank by rank (64 bytes), to dst. */
void copy_board(struct psion_position *pos, uint8_t *dst)
{
    for (int row = 0; row < 8; row++)
        for (int file = 0; file < 8; file++)
            *dst++ = CELL(pos, row * 0x20 + file * 2).piece;
}

/* The start of a search: the ply and the side to move kept, the history
 * started again, and the board copied. */
void search_start(struct psion_engine *eng)
{
    GAME(eng)->start_ply = (uint16_t)(GAME(eng)->ply);
    GAME(eng)->start_side = (uint8_t)(PSTATE(eng)->side);
    HIST(eng, HISTORY_FIRST - 1) = 0xFFFF;   /* the start mark */
    GAME(eng)->history_end = HISTORY_FIRST;
    copy_board(PSION_POS(eng), psion_o_start_position(eng));
}
