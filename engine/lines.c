/* Richard Lang's tables of the killer moves and of the lines found by the
 * search (Psion Chess 2.13, 0259:15CE..1632 and 163A..1649), rewritten
 * by hand from the lifted code (engine/lifted.c).
 *
 * Freely distributable by permission of Richard Lang; not under this
 * project's MIT licence (see LICENSE).
 *
 * `ply` is the ply times two (7076). The killer of a ply is the word at
 * 6FFE+ply (a quiet move: neither of the bits 3 of its fourth byte); the
 * line of a ply is 9 words at 7090+9*ply, ending in 0, the line of the
 * next ply following at 7090+9*(ply+2). From the ply 11h on only the
 * killer is kept.
 *
 *   15CE  the move at `entry` as the ply's killer, and as the first move
 *         of its line, followed by the next ply's line (but at the ply
 *         10h)
 *   15FF  the same, with the move alone as the line
 *   163A  1B1D (does the move at SI give check), then DX = the bound at
 *         704A+[7076] (the ply's), AX = [7076]+1; a per-ply routine of
 *         the even steps, with Lang's registers
 *
 * Only the search calls 15CE and 15FF (it reads none of the registers
 * they leave: they keep AX and SI).
 */
#include "psion_engine.h"
#include "handwritten.h"
#include "psion_vars.h"

/* The killer, for a quiet move. */
static void killer(uint16_t ply, uint16_t entry)
{
    if ((get8((uint16_t)(entry + 3)) & 0x03) == 0)
        set16((uint16_t)(0x6FFE + ply), get16(entry));
}

static uint16_t line_of(uint16_t ply) { return (uint16_t)(0x7090 + 9 * ply); }

/* From the ply 11h on (the sign of ply - 11h, a byte): the killer
 * alone (1623). */
static int deep(uint16_t ply) { return !((uint8_t)((uint8_t)ply - 0x11) & 0x80); }

/* 15CE */
void store_line(uint16_t ply, uint16_t entry)
{
    killer(ply, entry);
    if (deep(ply))
        return;
    uint16_t at = line_of(ply);
    set16(at, get16(entry));
    at = (uint16_t)(at + 2);
    if ((uint8_t)ply == 0x10)
        return;
    uint16_t w;
    do {
        w = get16((uint16_t)(at + 0x10));
        set16(at, w);
        at = (uint16_t)(at + 2);
    } while (w != 0);
}

/* 15FF */
void store_move(uint16_t ply, uint16_t entry)
{
    killer(ply, entry);
    if (deep(ply))
        return;
    set16(line_of(ply), get16(entry));
}

/* 163A */
uint32_t psion_check_and_bound(struct psion_regs *r)
{
    if (psion_gives_check(r) != HAND_RET)
        psion_fault(0x163A, "1B1D returned elsewhere");
    r->ax = get16(0x7076);
    uint32_t s = (uint32_t)0x704C + r->ax;
    r->bx = (uint16_t)s;
    r->dx = get16((uint16_t)(r->bx - 2));
    r->ax = (uint16_t)(r->ax + 1);
    /* the flags of inc ax (CF from the add before) */
    r->cf = s > 0xFFFF;
    r->zf = r->ax == 0;
    r->sf = (uint8_t)(r->ax >> 15);
    r->pf = psion_parity[(uint8_t)r->ax];
    return HAND_RET;
}
