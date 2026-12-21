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

/* The regions of Lang's data segment that are loaded from the image,
 * and the objects they go to. */
static const struct region {
    uint8_t *obj;
    uint16_t lo, hi;
} regions[] = {
#define R(name, lo, hi) { psion_o_##name, lo, hi }
    { (uint8_t *)&psion_posv, 0x5A42, 0x5A61 },     /* the position's variables */
    { (uint8_t *)&psion_state, 0x5A62, 0x5A85 },    /* struct state */
    { (uint8_t *)psion_routines, 0x5A92, 0x5AB9 },  /* the per-ply routines */
    R(board, 0x5ABA, 0x60FF),       /* the board, the attack tables */
    R(tables, 0x6100, 0x6DFF),      /* the evaluation's tables */
    { (uint8_t *)psion_pieces, 0x6700, 0x67FF },    /* the piece lists */
    { (uint8_t *)&psion_search, 0x6FFE, 0x7161 },   /* struct search_vars */
    { (uint8_t *)&psion_game, 0x7256, 0x7269 },     /* struct game_vars */
    { (uint8_t *)psion_history, 0x7272, 0x7AFF },   /* the history */
    R(lists, 0x7B00, 0x9077),       /* the move lists */
    { (uint8_t *)psion_bounds, 0x704A, 0x7075 },    /* the bounds (over the set-up's
                                       counts in Lang's code: stored
                                       after them) */
    { (uint8_t *)psion_book_path, 0x8878, 0x88B7 }, /* the book's path */
    { (uint8_t *)&psion_display, 0x0352, 0x0357 },  /* the display's state */
    { psion_text, 0x039B, 0x03DA },                 /* the text line */
    { (uint8_t *)psion_sorted, 0x03DC, 0x0407 },    /* the sub-search's sorted list */
    { (uint8_t *)&psion_scratch, 0x06FC, 0x0709 },  /* the generator's, the evaluation's */
    { (uint8_t *)&psion_book, 0x2640, 0x2643 },     /* the book's choice, the list end */
    R(game_board, 0x5A00, 0x5A41),  /* the game's board */
    { (uint8_t *)psion_roots, 0x6E00, 0x6FFB },     /* the root moves' table */
    { &psion_text_in_use, 0x71A3, 0x71A3 },         /* the text line in use */
    R(start_position, 0x7216, 0x7255), /* the game's start position */   /* the book's path (over the lists'
                                       memory in Lang's code: stored
                                       after them) */
#undef R
};

#define OBJ(name, size) uint8_t psion_o_##name[size] __attribute__((aligned(16)))
struct pos_vars psion_posv;
struct state psion_state;
uint16_t psion_routines[20];
OBJ(board, 0x646);
OBJ(tables, 0xD00);
struct pieces psion_pieces[2];
struct search_vars psion_search;
struct game_vars psion_game;
uint8_t psion_user_lists[0xF78];         /* 0 in the image: not loaded */
uint16_t psion_kept[KEPT_WORDS];           /* the same */
uint16_t psion_history[HISTORY_WORDS];
OBJ(lists, 0x1578);
uint16_t psion_book_path[BOOK_PATH_WORDS];
uint16_t psion_bounds[22];
struct display_vars psion_display;
uint8_t psion_text[0x40];
uint16_t psion_sorted[0x16];
struct scratch psion_scratch;
struct book_vars psion_book;
OBJ(game_board, 0x42);
uint16_t psion_roots[0xFE];
uint8_t psion_text_in_use;
OBJ(start_position, 0x40);

#define NREGIONS (sizeof regions / sizeof regions[0])

static void place_table(void);

/* The bytes of Psion's interface the game loop reads (psion_ui8()). */
static uint8_t ui_letters[0x0370 - 0x0358];     /* 0358..036F */
static uint8_t ui_tables[0x06F0 - 0x0682];      /* 0682..06EF */
static uint8_t ui_keys[0x4060 - 0x4038];        /* 4038..405F */

uint8_t psion_ui8(uint16_t a)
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
void psion_engine_load(const uint8_t *image)
{
    place_table();
    for (unsigned k = 0; k < NREGIONS; k++) {
        const struct region *r = &regions[k];
        memcpy(r->obj, image + r->lo, (unsigned)(r->hi - r->lo + 1));
    }
    memcpy(ui_letters, image + 0x0358, sizeof ui_letters);
    memcpy(ui_tables, image + 0x0682, sizeof ui_tables);
    memcpy(ui_keys, image + 0x4038, sizeof ui_keys);
}

/* psion_place()'s table for addresses not known when compiling. */
uint8_t psion_region_of[65536];
intptr_t psion_region_delta[32];

static void place_table(void)
{
    static const struct { uint8_t *obj; uint16_t base, lo, hi; } order[] = {
#define X(obj, base, lo, hi) { obj, base, lo, hi },
        PSION_REGIONS(X)
#undef X
    };
    unsigned n = sizeof order / sizeof order[0];
    if (n >= sizeof psion_region_delta / sizeof psion_region_delta[0])
        psion_fault(0, "too many regions");
    for (unsigned k = n; k-- > 0;) {       /* the first in the order wins */
        psion_region_delta[k + 1] = (intptr_t)order[k].obj - order[k].base;
        memset(psion_region_of + order[k].lo, (int)(k + 1),
               (size_t)(order[k].hi - order[k].lo + 1));
    }
}

void psion_place_fault(uint16_t a)
{
    psion_fault(a, "not an address of the engine's structures");
}

