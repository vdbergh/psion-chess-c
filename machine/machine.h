/* The model of the 8086 that the lifted engine runs on.
 *
 * Written for this project; contains nothing from Psion Chess. The
 * engine uses only its data segment (SS = ES = DS), so memory is a
 * single 64 KB segment with 16-bit wrap-around. Only the flags the
 * engine reads are modelled: CF, ZF, SF, PF, and the direction flag.
 */
#ifndef PSION_MACHINE_H
#define PSION_MACHINE_H

#include <stdint.h>

struct psion_regs {
    uint16_t ax, bx, cx, dx, si, di, bp, sp;
    uint8_t cf, zf, sf, pf, df;
};

/* The engine's data segment (DS = SS = ES). */
extern uint8_t psion_mem[65536];

/* Parity of a byte: 1 if the number of set bits is even (PF). */
extern const uint8_t psion_parity[256];

static inline uint8_t psion_rb(uint16_t a) { return psion_mem[a]; }

static inline uint16_t psion_rw(uint16_t a)
{
    return (uint16_t)(psion_mem[a] | (psion_mem[(uint16_t)(a + 1)] << 8));
}

static inline void psion_wb(uint16_t a, uint8_t v) { psion_mem[a] = v; }

static inline void psion_ww(uint16_t a, uint16_t v)
{
    psion_mem[a] = (uint8_t)v;
    psion_mem[(uint16_t)(a + 1)] = (uint8_t)(v >> 8);
}

#endif
