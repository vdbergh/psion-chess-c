/* Richard Lang's set-up of the search board from the game's board
 * (Psion Chess 2.13, 0259:33D9..3510), rewritten by hand from the lifted
 * code (tools/lift.py).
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
 *         5A48/5A4A), here slot numbers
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

struct lists {
    uint16_t material;  /* BP: 8000h plus the pieces' values */
};

/* 3483: the pieces of the kinds `kind` (the bits 38h of their code) put
 * on the search board and in their lists. 0 if one cannot be. */
static int put_pieces(struct psion_engine *eng, uint8_t kind, struct lists *l)
{
    for (int i = 0; ; i++) {
        uint8_t piece = GAME_BOARD(eng, i);
        if (!piece)
            continue;
        if ((piece & 0x38) != kind) {
            if (piece == 0xFF)
                return 1;
            continue;
        }
        /* The square: 0..63 to the 0x88 offset (rank * 20h + file * 2). */
        int square = ((i << 2) & 0xE0) + ((i << 1) & 0x0E);
        uint8_t code = psion_parity[piece] ? (uint8_t)(piece ^ 0x40) : piece;
        set_piece(PSION_POS(eng), square, code);
        /* Its slot in the list of its colour: one lower each. */
        int black = (code & 0x80) != 0;
        int n = --POSV(eng)->first[black];
        if (n < 0)
            return 0;                   /* more than 16 */
        set_slot(PSION_POS(eng), square, SLOT_BYTE(black, n));
        /* The slot's four words: the square, and from the kind's entry
         * in the table at 073E (8 bytes each), three words. */
        struct pieces *list = PIECES(eng, black);
        uint16_t entry = (uint16_t)(0x073E + (code & 0xB8));
        list->at[n] = (uint16_t)square;
        list->eval[n] = data16(entry);
        list->gen[n] = data16((uint16_t)(entry + 2));
        uint16_t attacks = data16((uint16_t)(entry + 4));
        list->flags[n] = attacks;
        /* The piece's value on its square, from the kind's table. */
        uint16_t value = eval16(eng, (uint16_t)((square & 0xFF) + data16((uint16_t)(entry + 6))));
        if (!value)
            return 0;
        l->material = (uint16_t)(l->material + value);
        /* Its attacks (AH of the last word: the kind for 1F16). */
        if (attacks >> 8)
            psion_attacks_add(PSION_POS(eng), (uint8_t)square, (uint8_t)(attacks >> 8));
    }
}

int setup_board(struct psion_engine *eng)
{
    /* The search board's squares, the attack tables, the pawns' masks
     * (word by word, as Lang's rep stosw: the analysis counts the writes
     * of 0 to the search board, see adapter/nodes.cpp). */
    for (int row = 0; row < 8; row++)
        for (int file = 0; file < 8; file++)
            set_cell(PSION_POS(eng), row * 0x20 + file * 2, 0);
    clear_attack_tables(PSION_POS(eng));
    for (int k = 2; k < 0x10; k++)
        POSV(eng)->pawn_files[k] = 0;
    POSV(eng)->pawn_score = POSV(eng)->last_file = 0;     /* 5A60, 5A61 with them */
    struct lists l = { 0x8000 };
    POSV(eng)->first[0] = POSV(eng)->first[1] = 16;
    /* The kings first: one each. */
    if (!put_pieces(eng, 0x00, &l))
        return 0;
    if (POSV(eng)->first[0] != 15 || POSV(eng)->first[1] != 15)
        return 0;
    if (!put_pieces(eng, 0x10, &l) || !put_pieces(eng, 0x08, &l) ||
        !put_pieces(eng, 0x18, &l))
        return 0;
    /* The ends of the lists without the pawns. */
    POSV(eng)->head[0] = POSV(eng)->first[0];
    POSV(eng)->head[1] = POSV(eng)->first[1];
    if (!put_pieces(eng, 0x20, &l) || !put_pieces(eng, 0x28, &l))
        return 0;
    POSV(eng)->balance = l.material;
    return 1;
}

int new_board(struct psion_engine *eng)
{
    GAME(eng)->ply = 0;
    /* 5A6A..5A73 cleared: the modes, the move made last, the side. */
    LOOPV(eng)->mode = STATE(eng)->own_search = STATE(eng)->step_go_on = STATE(eng)->time_up = 0;
    set_emove(&STATE(eng)->last, 0);
    STATE(eng)->last.target = STATE(eng)->last.flags = 0;
    PSTATE(eng)->side = PSTATE(eng)->reversible = 0;
    /* The back ranks from the table at 072E, the pawns between. */
    for (int k = 0; k < 8; k++)
        GAME_BOARD(eng, k) = data8((uint16_t)(0x072E + k));
    for (int k = 0; k < 8; k++)
        GAME_BOARD(eng, 0x08 + k) = 0xAC;
    for (int k = 0; k < 0x20; k++)
        GAME_BOARD(eng, 0x10 + k) = 0;
    for (int k = 0; k < 8; k++)
        GAME_BOARD(eng, 0x30 + k) = 0x2C;
    for (int k = 0; k < 8; k++)
        GAME_BOARD(eng, 0x38 + k) = data8((uint16_t)(0x0736 + k));
    return setup_board(eng);
}
