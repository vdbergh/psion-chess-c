/* The engine's data objects, filled from the image of Psion's data
 * segment (psion_engine_load()), the bytes of Psion's interface the game
 * loop reads, and the table that maps Lang's addresses to the objects
 * (psion_place(), engine/psion_vars.h; docs/porting/data.md).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"
#include <string.h>
#include <stddef.h>
#include <stdlib.h>

/* The regions of Lang's data segment that are loaded from the image,
 * and the objects they go to. */
static const struct region {
    size_t off;
    uint16_t lo, hi;
} regions[] = {
#define R(name, lo, hi) { offsetof(struct psion_engine, o_##name), lo, hi }
#define RS(name, lo, hi) { offsetof(struct psion_engine, sr.o_##name), lo, hi }
#define RP(name, lo, hi) { offsetof(struct psion_engine, sr.pos.o_##name), lo, hi }
    { offsetof(struct psion_engine, sr.pos.posv), 0x5A42, 0x5A61 },     /* the position's variables */
    { offsetof(struct psion_engine, sr.state), 0x5A62, 0x5A85 },    /* struct state */
    /* The fields of Lang's state and game variables that are the
     * position's (struct pos_state) and the game loop's (struct
     * loop_vars), from their addresses (after the structures). */
#define F(member, lo, hi) { offsetof(struct psion_engine, member), lo, hi },
    F(sr.pos.pstate.king_white, 0x5A62, 0x5A63)
    F(sr.pos.pstate.king_black, 0x5A64, 0x5A65)
    F(sr.pos.pstate.side, 0x5A72, 0x5A72)
    F(sr.pos.pstate.reversible, 0x5A73, 0x5A73)
    F(loopv.mode, 0x5A6A, 0x5A6A)
    F(loopv.takeback_end, 0x5A74, 0x5A75)
    F(loopv.analysis, 0x7259, 0x7259)
    F(loopv.user, 0x725B, 0x725B)
    F(loopv.shown, 0x725C, 0x725C)
    F(loopv.two_player, 0x7262, 0x7262)
#undef F
    { offsetof(struct psion_engine, sr.routines), 0x5A92, 0x5AB9 },  /* the per-ply routines */
    RP(board, 0x5ABA, 0x60FF),       /* the board, the attack tables */
    RP(tables, 0x6100, 0x6DFF),      /* the evaluation's tables */
    { offsetof(struct psion_engine, sr.pos.pieces), 0x6700, 0x67FF },    /* the piece lists */
    { offsetof(struct psion_engine, sr.search), 0x6FFE, 0x7161 },   /* struct search_vars */
    { offsetof(struct psion_engine, sr.game), 0x7256, 0x7269 },     /* struct game_vars */
    { offsetof(struct psion_engine, sr.history), 0x7272, 0x7AFF },   /* the history */
    RS(lists, 0x7B00, 0x9077),       /* the move lists */
    { offsetof(struct psion_engine, sr.bounds), 0x704A, 0x7075 },    /* the bounds (over the set-up's
                                       counts in Lang's code: stored
                                       after them) */
    { offsetof(struct psion_engine, book_path), 0x8878, 0x88B7 }, /* the book's path */
    { offsetof(struct psion_engine, display), 0x0352, 0x0357 },  /* the display's state */
    { offsetof(struct psion_engine, text), 0x039B, 0x03DA },                 /* the text line */
    { offsetof(struct psion_engine, sr.sorted), 0x03DC, 0x0407 },    /* the sub-search's sorted list */
    { offsetof(struct psion_engine, sr.pos.scratch), 0x06FC, 0x0709 },  /* the generator's, the evaluation's */
    { offsetof(struct psion_engine, book), 0x2640, 0x2643 },     /* the book's choice, the list end */
    R(game_board, 0x5A00, 0x5A41),  /* the game's board */
    { offsetof(struct psion_engine, sr.roots), 0x6E00, 0x6FFB },     /* the root moves' table */
    { offsetof(struct psion_engine, text_in_use), 0x71A3, 0x71A3 },         /* the text line in use */
    R(start_position, 0x7216, 0x7255), /* the game's start position */   /* the book's path (over the lists'
                                       memory in Lang's code: stored
                                       after them) */
#undef R
#undef RS
#undef RP
};

struct psion_engine *psion_engine_new(void)
{
    return calloc(1, sizeof(struct psion_engine));
}

void psion_engine_free(struct psion_engine *eng)
{
    free(eng);
}

#define NREGIONS (sizeof regions / sizeof regions[0])


/* The bytes of Psion's interface the game loop reads (psion_ui8()). */
#define ui_letters (eng->ui_letters)
#define ui_tables (eng->ui_tables)
#define ui_keys (eng->ui_keys)

uint8_t psion_ui8(struct psion_engine *eng, uint16_t a)
{
    if (IN(a, 0x0358, 0x036F))
        return ui_letters[a - 0x0358];
    if (IN(a, 0x0682, 0x06EF))
        return ui_tables[a - 0x0682];
    if (IN(a, 0x4038, 0x405F))
        return ui_keys[a - 0x4038];
    psion_fault(a, "not an address of Psion's interface data");
}

/* From the start-up image: the structures, and the interface's bytes.
 * The image's bytes are copied as they are: the regions of word fields
 * are all 0 in it (or, the sub-search's stop word, FFFFh), so that the
 * byte order does not matter; the others are bytes. */
void psion_engine_load(struct psion_engine *eng, const uint8_t *image)
{
    for (unsigned k = 0; k < NREGIONS; k++) {
        const struct region *r = &regions[k];
        memcpy((uint8_t *)eng + r->off, image + r->lo, (unsigned)(r->hi - r->lo + 1));
    }
    memcpy(ui_letters, image + 0x0358, sizeof ui_letters);
    memcpy(ui_tables, image + 0x0682, sizeof ui_tables);
    memcpy(ui_keys, image + 0x4038, sizeof ui_keys);
}

void psion_place_fault(uint16_t a)
{
    psion_fault(a, "not an address of the engine's structures");
}

