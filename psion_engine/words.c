/* Psion's move words as the interface's moves (words.h).
 *
 * Written for this project; contains nothing from Psion Chess.
 */
#include "words.h"

/* A board offset (a8 = 00h, ..., h1 = EEh; the bits 11h ignored) as a
 * square number. */
static uint8_t square_of(uint8_t offset)
{
    return (uint8_t)(((offset >> 5) & 7) * 8 + ((offset >> 1) & 7));
}

void psion_word_move(const char board[64], uint16_t w, struct psion_move *m)
{
    m->from = square_of((uint8_t)(w >> 8));
    m->to = square_of((uint8_t)w);
    char piece = board[m->from];
    int row = m->to >> 3;
    m->promotion = (piece == 'P' && row == 0) || (piece == 'p' && row == 7)
                 ? "QRBN"[((w >> 8) & 1) | ((w >> 11) & 2)] : 0;
}

void psion_apply_move(char board[64], const struct psion_move *m)
{
    char piece = board[m->from];
    if (!piece)
        return;
    int files = (m->to & 7) - (m->from & 7);
    if ((piece == 'K' || piece == 'k') && (files == 2 || files == -2)) {
        /* Castling: the rook from its corner to beside the king. */
        int rook = files > 0 ? m->from + 3 : m->from - 4;
        board[m->from + files / 2] = board[rook];
        board[rook] = 0;
    }
    if ((piece == 'P' || piece == 'p') && files != 0 && !board[m->to])
        board[(m->from & ~7) | (m->to & 7)] = 0;     /* en passant */
    board[m->to] = !m->promotion ? piece
                 : piece == 'P' ? m->promotion : (char)(m->promotion - 'A' + 'a');
    board[m->from] = 0;
}
