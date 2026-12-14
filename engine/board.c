/* Richard Lang's set-up of the search board from the game's board
 * (Psion Chess 2.13, 0259:33D9..3510), rewritten by hand from the lifted
 * code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 *   33D9  a new game: the start position on the game's board (5A00, 64
 *         bytes, a8 first; FFh after it), then 3407
 *   3407  the search board (5B00, 0x88 words: the piece's code, and its
 *         slot in the piece lists) from the game's board: the lists of
 *         the white (6720 down) and black (67A0 down) pieces, the kings
 *         first, then by kind (3483); the attack tables (5C80..607F) and
 *         the pawns' file masks (5A52..5A61) built anew, the material
 *         (5A42); the lists' ends in 5A44/5A46 (and, without the pawns,
 *         5A48/5A4A)
 *
 * A position that cannot be set up (not one king of each colour, more
 * than 16 pieces of a colour, a piece where it has no value, such as a
 * pawn on its last rank) goes in Lang's code to 26E0, ILLEGAL POSITION:
 * here setup_board() returns 0, and the game loop goes there.
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* The game's board and the search board. */
#define GAME_BOARD 0x5A00
#define SEARCH_BOARD 0x5B00

struct lists {
    uint16_t material;  /* BP: 8000h plus the pieces' values */
};

/* 3483: the pieces of the kinds `kind` (the bits 38h of their code) put
 * on the search board and in their lists. 0 if one cannot be. */
static int put_pieces(uint8_t kind, struct lists *l)
{
    for (uint16_t at = GAME_BOARD; ; at++) {
        uint8_t piece = mem8(at);
        if (!piece)
            continue;
        if ((piece & 0x38) != kind) {
            if (piece == 0xFF)
                return 1;
            continue;
        }
        /* The square: 0..63 to the 0x88 offset (rank * 20h + file * 2). */
        uint8_t i = (uint8_t)(at - GAME_BOARD);
        uint16_t square = (uint16_t)((((i << 2) & 0xE0) + ((i << 1) & 0x0E)));
        uint16_t where = (uint16_t)(SEARCH_BOARD + square);
        uint8_t code = psion_parity[piece] ? (uint8_t)(piece ^ 0x40) : piece;
        set_pos8(where, code);
        /* Its slot in the list of its colour: 2 bytes lower each. */
        uint16_t slot;
        if (code & 0x80) {
            POSV->first[1] = (uint16_t)((POSV->first[1] & 0xFF00) | (uint8_t)(POSV->first[1] - 2));
            slot = POSV->first[1];
            if (slot == 0x677E)
                return 0;
        } else {
            POSV->first[0] = (uint16_t)(POSV->first[0] - 2);
            slot = POSV->first[0];
            if (slot == 0x66FE)
                return 0;
        }
        set_pos8((uint16_t)(where + 1), (uint8_t)slot);
        /* The list's four tables: the square, and from the kind's entry
         * in the table at 073E (8 bytes each), three words. */
        uint16_t entry = (uint16_t)(0x073E + (code & 0xB8));
        set_pos16((uint16_t)(slot + 0x40), where);
        set_pos16(slot, data16(entry));
        set_pos16((uint16_t)(slot + 0x20), data16((uint16_t)(entry + 2)));
        uint16_t attacks = data16((uint16_t)(entry + 4));
        set_pos16((uint16_t)(slot + 0x60), attacks);
        /* The piece's value on its square, from the kind's table. */
        uint16_t value = eval16((uint16_t)((where & 0xFF) + data16((uint16_t)(entry + 6))));
        if (!value)
            return 0;
        l->material = (uint16_t)(l->material + value);
        /* Its attacks (AH of the last word: the kind for 1F16). */
        if (attacks >> 8)
            psion_attacks_add((uint8_t)where, (uint8_t)(attacks >> 8));
    }
}

int setup_board(void)
{
    /* The search board's squares, the attack tables, the pawns' masks
     * (word by word, as Lang's rep stosw: the analysis counts the writes
     * of 0 to the search board, see adapter/nodes.cpp). */
    for (unsigned row = 0; row < 8; row++)
        for (unsigned k = 0; k < 16; k += 2)
            set_pos16((uint16_t)(SEARCH_BOARD + row * 0x20 + k), 0);
    for (unsigned k = 0; k < 0x400; k += 2)
        set_pos16((uint16_t)(0x5C80 + k), 0);
    for (unsigned k = 0; k < 0x0E; k++)
        set_pawn8((uint16_t)(0x5A52 + k), 0);
    POSV->pawn_word = 0;                /* 5A60, 5A61 with them */
    struct lists l = { 0x8000 };
    POSV->first[0] = 0x6720;
    POSV->first[1] = 0x67A0;
    /* The kings first: one each. */
    if (!put_pieces(0x00, &l))
        return 0;
    if (POSV->first[0] != 0x671E || POSV->first[1] != 0x679E)
        return 0;
    if (!put_pieces(0x10, &l) || !put_pieces(0x08, &l) ||
        !put_pieces(0x18, &l))
        return 0;
    /* The ends of the lists without the pawns. */
    POSV->head[0] = POSV->first[0];
    POSV->head[1] = POSV->first[1];
    if (!put_pieces(0x20, &l) || !put_pieces(0x28, &l))
        return 0;
    POSV->balance = l.material;
    POSV->first[0] = (uint16_t)(POSV->first[0] + 0x40);
    POSV->first[1] = (uint16_t)(POSV->first[1] + 0x40);
    return 1;
}

int new_board(void)
{
    GAME->ply = 0;
    for (unsigned k = 0; k < 10; k += 2)
        set_var16((uint16_t)(0x5A6A + k), 0);
    /* The back ranks from the table at 072E, the pawns between. */
    for (unsigned k = 0; k < 8; k++)
        set_mem8((uint16_t)(GAME_BOARD + k), data8((uint16_t)(0x072E + k)));
    for (unsigned k = 0; k < 8; k++)
        set_mem8((uint16_t)(GAME_BOARD + 0x08 + k), 0xAC);
    for (unsigned k = 0; k < 0x20; k++)
        set_mem8((uint16_t)(GAME_BOARD + 0x10 + k), 0);
    for (unsigned k = 0; k < 8; k++)
        set_mem8((uint16_t)(GAME_BOARD + 0x30 + k), 0x2C);
    for (unsigned k = 0; k < 8; k++)
        set_mem8((uint16_t)(GAME_BOARD + 0x38 + k), data8((uint16_t)(0x0736 + k)));
    return setup_board();
}
