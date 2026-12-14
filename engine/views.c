/* The ranges of the data segment the engine reads and writes through
 * typed views (engine/psion_vars.h, docs/data.md). Written for this
 * project's check of the routines rewritten by hand (tools/lift.py): a
 * view's accesses bypass the access hook, so for these bytes the check
 * compares the values left, not how each byte was first accessed.
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"
#include <string.h>

static const struct { uint16_t lo, hi; } views[] = {
    { 0x7256, 0x7269 },     /* struct game_vars */
    { 0x5A62, 0x5A85 },     /* struct state */
    { 0x5A92, 0x5AB9 },     /* PLY_ROUTINE */
    { 0x6FFE, 0x7027 },     /* KILLER */
    { 0x704A, 0x7075 },     /* BOUND */
    { 0x7076, 0x708F },     /* PLY2, LIST_BASE */
    { 0x7090, 0x7123 },     /* LINE */
    { 0x7136, 0x7161 },     /* struct vars7136 */
    { 0x6100, 0x66FF },     /* the evaluation's tables (eval8() ...) */
    { 0x6800, 0x6DFF },
    { 0x7272, 0x7AFF },     /* the history (hist16() ...) */
    { 0x7B00, 0x9077 },     /* the move lists (ENTRY, ml8() ...), the
                               saved board at 7C38, the book's path */
    { 0x5A42, 0x5A61 },     /* the position: its variables (POSV) */
    { 0x5ABA, 0x60FF },     /* the board (CELL), the attack tables
                               (ATTACKS, RAYS) and what is between */
    { 0x6700, 0x67FF },     /* the piece lists (PIECES) */
    { 0x0352, 0x0357 },     /* the rest, through mem8() and the like */
    { 0x039B, 0x03DA },
    { 0x03DC, 0x0407 },
    { 0x06FC, 0x0709 },
    { 0x2640, 0x2643 },
    { 0x5A00, 0x5A41 },
    { 0x6E00, 0x6FFB },
    { 0x71A3, 0x71A3 },
    { 0x7216, 0x7255 },
};

int psion_viewed(uint16_t a)
{
    for (unsigned k = 0; k < sizeof views / sizeof views[0]; k++)
        if (a >= views[k].lo && a <= views[k].hi)
            return 1;
    return 0;
}

/* The structures' own memory (docs/data.md, "Order of work", step 4): in
 * the UCI program, the regions below live in these objects, laid out as
 * in Lang's segment (psion_place(), engine/psion_vars.h). The builds
 * compared with his code (PSION_ACCESS) keep them in the segment. */
static const struct region {
    uint8_t *obj;
    uint16_t lo, hi;
} regions[] = {
#define R(name, lo, hi) { psion_o_##name, lo, hi }
    R(posv, 0x5A42, 0x5A61),        /* the position's variables */
    R(state, 0x5A62, 0x5A85),       /* struct state */
    R(routines, 0x5A92, 0x5AB9),    /* the per-ply routines */
    R(board, 0x5ABA, 0x60FF),       /* the board, the attack tables */
    R(tables, 0x6100, 0x6DFF),      /* the evaluation's tables */
    R(pieces, 0x6700, 0x67FF),      /* the piece lists */
    R(search, 0x6FFE, 0x7161),      /* killers .. lines, struct vars7136 */
    R(game, 0x7256, 0x7269),        /* struct game_vars */
    R(history, 0x7272, 0x7AFF),     /* the history */
    R(lists, 0x7B00, 0x9077),       /* the move lists */
    R(bounds, 0x704A, 0x7075),      /* the bounds (over the set-up's
                                       counts in Lang's code: stored
                                       after them) */
    R(book_path, 0x8878, 0x88B7),
    R(display, 0x0352, 0x0357),     /* the display's state */
    R(text, 0x039B, 0x03DA),        /* the text line */
    R(sorted, 0x03DC, 0x0407),      /* the sub-search's sorted list */
    R(scratch, 0x06FC, 0x0709),     /* the generator's, the evaluation's */
    R(book_choice, 0x2640, 0x2643), /* the book's choice, the list end */
    R(game_board, 0x5A00, 0x5A41),  /* the game's board */
    R(roots, 0x6E00, 0x6FFB),       /* the root moves' table */
    R(line_in_use, 0x71A3, 0x71A3), /* the text line in use */
    R(start_position, 0x7216, 0x7255), /* the game's start position */   /* the book's path (over the lists'
                                       memory in Lang's code: stored
                                       after them) */
#undef R
};

#define OBJ(name, size) uint8_t psion_o_##name[size] __attribute__((aligned(16)))
OBJ(posv, 0x20);
OBJ(state, 0x24);
OBJ(routines, 0x28);
OBJ(board, 0x646);
OBJ(tables, 0xD00);
OBJ(pieces, 0x100);
OBJ(search, 0x164);
OBJ(game, 0x14);
OBJ(history, 0x88E);
OBJ(lists, 0x1578);
OBJ(book_path, 0x40);
OBJ(bounds, 0x2C);
OBJ(display, 0x06);
OBJ(text, 0x40);
OBJ(sorted, 0x2C);
OBJ(scratch, 0x0E);
OBJ(book_choice, 0x04);
OBJ(game_board, 0x42);
OBJ(roots, 0x1FC);
OBJ(line_in_use, 0x01);
OBJ(start_position, 0x40);

#define NREGIONS (sizeof regions / sizeof regions[0])

static void place_table(void);

/* After the start-up image is loaded: the structures from it, and their
 * old places in the segment marked (an access there is a fault). */
void psion_views_load(void)
{
#ifndef PSION_ACCESS
    place_table();
    for (unsigned k = 0; k < NREGIONS; k++) {
        const struct region *r = &regions[k];
        unsigned n = (unsigned)(r->hi - r->lo + 1);
        memcpy(r->obj, psion_mem + r->lo, n);
        memset(psion_moved + r->lo, 1, n);
    }
#endif
}

/* The structures written back into the segment at their old places (the
 * validation's dumps of it). */
void psion_views_store(void)
{
#ifndef PSION_ACCESS
    for (unsigned k = 0; k < NREGIONS; k++) {
        const struct region *r = &regions[k];
        memcpy(psion_mem + r->lo, r->obj, (unsigned)(r->hi - r->lo + 1));
    }
#endif
}

/* psion_place()'s table for addresses not known when compiling. */
uint8_t psion_region_of[65536];
intptr_t psion_region_delta[32];

static void place_table(void)
{
    static const struct { uint8_t *obj; uint16_t base, lo, hi; } order[] = {
#define X(name, base, lo, hi) { psion_o_##name, base, lo, hi },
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

void psion_moved_fault(uint16_t a)
{
    psion_fault(a, "an access to a structure's old place in the segment");
}
