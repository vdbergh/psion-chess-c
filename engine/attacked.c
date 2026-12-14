/* Richard Lang's test whether a square is attacked (Psion Chess 2.13,
 * 0259:1B1D..1BED: the entries 1B1D, 1B46, 1B4B, 1B69 and 1B6F),
 * rewritten by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * The test walks a side's list of piece squares (the words at [slot+40h]
 * of the piece lists, see docs/stack.md, pattern 2) and asks for each
 * piece whether it attacks the target square. The table at 055C/055D,
 * indexed by the piece's square minus the target, gives the step along
 * which the piece could attack (055C) and the kinds of pieces that can
 * (055D). A slider's line is followed to see whether it is blocked. A
 * piece whose code has none of the bits 3Ah ends the list (after it,
 * the walk stops); a king attacks a square only if it is not defended
 * (and a defended square ends the walk).
 *
 * The walk (struct walk) gives whether a piece attacks the square, its
 * code and its square, and where the walk stopped, so that it can go on
 * to a second attacker (1B6F). The entries with Lang's registers:
 *   1B46  the square in AX; whose pieces from the colour on it
 *   1B4B  the square in BX, the colour in ZF
 *   1B69  the list from AX (its head; 40h on is the squares)
 *   1B6F  the squares from AX, after the piece in CL (a second one)
 *   1B1D  whether the move at SI gives check, and double check: flags
 *         written into its move-list entry
 * return ZF clear if a piece attacks, with DL its square's low byte, AX
 * where the walk stopped and SI kept; their registers at the return are
 * Lang's (checked at each call: their callers read them).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* One step of the walk: the registers it uses, by name. */
struct walker {
    uint16_t at;        /* SI: the next of the list's squares */
    uint16_t target;    /* BX */
    uint16_t line;      /* DI */
    uint16_t ax;
    uint8_t code;       /* CL: the piece's code */
    uint8_t kinds;      /* CH */
};

static void result(struct walk *w, const struct walker *k, int found)
{
    w->found = found;
    w->next = k->at;
    w->cx = (uint16_t)(k->kinds << 8 | k->code);
    w->di = k->line;
    w->ax = k->ax;
}

/* 1BA8: no piece attacks the square. */
static int none(struct walk *w, struct walker *k)
{
    w->has_slot = 0;
    result(w, k, 0);
    w->cf = 0;
    w->zf = 1;
    w->sf = 0;
    w->pf = 1;
    return 0;
}

static void flags_of(struct walk *w, uint8_t v)
{
    w->cf = 0;
    w->zf = v == 0;
    w->sf = v >> 7;
    w->pf = psion_parity[v];
}

/* The walk from 1B76 (go_on 0) or 1B71 (go_on 1: first, whether the
 * list goes on after the piece in code). */
static int walk_from(struct walk *w, struct walker *k, int go_on)
{
    for (;;) {
        if (go_on) {
            /* 1B71 */
            k->code &= 0x3A;
            if (k->code == 0)
                return none(w, k);
        }
        go_on = 1;
        /* 1B76: the next square of the list and the piece on it */
        k->kinds = 0;
        k->code = 0;
        uint16_t sq = at_word(k->at);
        k->at = (uint16_t)(k->at + 2);
        k->ax = k->line;
        k->line = sq;
        k->code = CELL(sq - BOARD_AT).piece;
        if (psion_parity[k->code]) {
            go_on = 0;          /* an empty slot */
            continue;
        }
        k->line = (uint16_t)(sq - k->target);
        k->kinds = data8((uint16_t)(k->line + 0x055D));
        if (k->kinds == 0)
            continue;
        k->kinds &= k->code;
        if (k->kinds == 0)
            continue;
        k->kinds &= 0x13;
        if (k->kinds == 0) {
            /* 1BC2: a knight (no step) or a pawn (a step) */
            uint8_t step = data8((uint16_t)(k->line + 0x055C));
            k->ax = (uint16_t)((k->ax & 0xFF00) | step);
            if (step != 0) {
                /* 1BAD: a pawn attacks only forwards: the step's sign
                 * against its colour. */
                if (!(k->code & 0x08)) {
                    go_on = 0;
                    continue;
                }
                uint8_t v = (uint8_t)(step ^ k->code);
                k->ax = (uint16_t)((k->ax & 0xFF00) | v);
                if (v & 0x40) {
                    go_on = 0;
                    continue;
                }
                v &= 0x03;
                k->ax = (uint16_t)((k->ax & 0xFF00) | v);
                if (v == 0) {
                    go_on = 0;
                    continue;
                }
                w->has_slot = 1;
                w->slot = (uint8_t)at_word((uint16_t)(k->at - 2));
                result(w, k, 1);
                flags_of(w, v);
                return 1;
            }
            if (k->code & 0x08) {
                go_on = 0;
                continue;
            }
            goto attacked;
        }
        k->kinds = (uint8_t)(k->kinds - 1);
        if (k->kinds == 0) {
            /* 1BD7: the king: only if the square is not defended. */
            uint8_t d = ATTACKS(!(k->code & 0x80), k->target - BOARD_AT).near;
            k->ax = (uint16_t)((k->ax & 0xFF00) | d);
            if (d != 0)
                return none(w, k);
            w->has_slot = 1;
            w->slot = (uint8_t)at_word((uint16_t)(k->at - 2));
            k->ax = (uint16_t)(k->ax + 1);
            result(w, k, 1);
            w->cf = 0;
            w->zf = k->ax == 0;
            w->sf = (uint8_t)(k->ax >> 15);
            w->pf = psion_parity[(uint8_t)k->ax];
            return 1;
        }
        /* 1B93: a slider: its line from the piece to the square. */
        k->ax = (uint16_t)(int16_t)(int8_t)data8((uint16_t)(k->line + 0x055C));
        k->line = (uint16_t)(k->line + k->target);
        k->kinds = 0;
        int blocked = 0;
        for (;;) {
            k->line = (uint16_t)(k->line - k->ax);
            if (k->target == k->line)
                break;
            k->kinds = CELL(k->line - BOARD_AT).piece;
            if (k->kinds != 0) {
                blocked = 1;
                break;
            }
        }
        if (blocked) {
            go_on = 0;
            continue;
        }
attacked:
        /* 1BCF */
        w->has_slot = 1;
        w->slot = (uint8_t)at_word((uint16_t)(k->at - 2));
        k->ax = (uint16_t)((k->ax & 0xFF00) | (uint8_t)(k->ax | 1));
        result(w, k, 1);
        flags_of(w, (uint8_t)k->ax);
        return 1;
    }
}

/* 1B69: the list whose head is `head`. */
int attacked_by_list(uint16_t head, uint16_t target, struct walk *w)
{
    struct walker k = { (uint16_t)((head & 0xFF00) | (uint8_t)(head + 0x40)),
                        target, w->di, 0, (uint8_t)w->cx, (uint8_t)(w->cx >> 8) };
    return walk_from(w, &k, 0);
}

/* 1B6F: on from where the walk stopped (w->next), after the piece in
 * w->cx's low byte. */
int attacked_more(uint16_t target, struct walk *w)
{
    struct walker k = { w->next, target, w->di, 0, (uint8_t)w->cx, (uint8_t)(w->cx >> 8) };
    return walk_from(w, &k, 1);
}

/* 1B4B: the target, white's pieces asked if `white` (Lang's ZF clear:
 * the piece on it is black), else black's; w->cx's low byte as Lang's
 * CL (or'ed into black's count). */
int attacked_by_side(uint16_t target, int white, struct walk *w)
{
    uint16_t head;
    uint8_t cl;
    if (white) {
        head = POSV->head[0];
        cl = ATTACKS(0, target - BOARD_AT).near;
        w->cx = (uint16_t)((w->cx & 0xFF00) | cl);
        if (cl == 0)
            return attacked_by_list(head, target, w);
        head = POSV->first[0];
    } else {
        cl = (uint8_t)((uint8_t)w->cx | ATTACKS(1, target - BOARD_AT).near);
        w->cx = (uint16_t)((w->cx & 0xFF00) | cl);
        head = POSV->first[1];
        if (cl == 0)
            return attacked_by_list(POSV->head[1], target, w);
    }
    /* 1B6B: the squares from there */
    struct walker k = { head, target, w->di, 0, (uint8_t)w->cx, (uint8_t)(w->cx >> 8) };
    return walk_from(w, &k, 0);
}

/* 1B46: the square `sq`, by the other colour than its piece's. */
int attacked_square(uint16_t sq, struct walk *w)
{
    uint8_t cl = 0x80 & CELL(sq - BOARD_AT).piece;
    w->cx = (uint16_t)((w->cx & 0xFF00) | cl);
    return attacked_by_side(sq, cl != 0, w);
}

/* --- Lang's registers --------------------------------------------- */

static struct walk walk_in(const struct psion_regs *r)
{
    struct walk w;
    w.cx = r->cx;
    w.di = r->di;
    return w;
}

static uint32_t walk_out(struct psion_regs *r, const struct walk *w)
{
    r->ax = w->next;
    r->cx = w->cx;
    r->di = w->di;
    if (w->has_slot)
        r->dx = (uint16_t)((r->dx & 0xFF00) | w->slot);
    r->cf = w->cf;
    r->zf = w->zf;
    r->sf = w->sf;
    r->pf = w->pf;
    return HAND_RET;
}

/* 1B69 */
uint32_t psion_attacked_list(struct psion_regs *r)
{
    struct walk w = walk_in(r);
    attacked_by_list(r->ax, r->bx, &w);
    return walk_out(r, &w);
}

/* 1B6F */
uint32_t psion_attacked_more(struct psion_regs *r)
{
    struct walk w = walk_in(r);
    w.next = r->ax;
    attacked_more(r->bx, &w);
    return walk_out(r, &w);
}

/* 1B4B */
uint32_t psion_attacked_side(struct psion_regs *r)
{
    struct walk w = walk_in(r);
    attacked_by_side(r->bx, !r->zf, &w);
    return walk_out(r, &w);
}

/* 1B46 */
uint32_t psion_attacked(struct psion_regs *r)
{
    struct walk w = walk_in(r);
    r->bx = r->ax;
    attacked_square(r->bx, &w);
    return walk_out(r, &w);
}

/* 1B1D: does the move whose entry is at SI give check? The king of the
 * side not to move (5A72) is looked at: bit 7 of the entry's fourth
 * byte, the checking piece's square in its third (1 if none, or for a
 * double check). */
uint32_t psion_gives_check(struct psion_regs *r)
{
    uint16_t entry = r->si;
    r->ax = PIECES(1)->at[15];
    if (STATE->side & 0x80)
        r->ax = (uint16_t)((r->ax & 0xFF00) | (uint8_t)PIECES(0)->at[15]);
    if (psion_attacked(r) != HAND_RET || r->zf) {
        set_var8((uint16_t)(entry + 2), 1);
        return HAND_RET;
    }
    /* Check: flag it, note the attacker, and look for a second one. */
    uint8_t f = (uint8_t)(ENTRY(entry)->flags | 0x80);
    set_var8((uint16_t)(entry + 3), f);
    set_var8((uint16_t)(entry + 2), (uint8_t)r->dx);
    if (psion_attacked_more(r) != HAND_RET || r->zf)
        return HAND_RET;
    set8((uint16_t)(entry + 2), 1);
    return HAND_RET;
}
