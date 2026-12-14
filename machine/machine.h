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

#ifdef __cplusplus
extern "C" {
#endif

struct psion_regs {
    uint16_t ax, bx, cx, dx, si, di, bp, sp;
    uint8_t cf, zf, sf, pf, df;
};

/* The engine's data segment (DS = SS = ES). */
/* Aligned for the engine's typed views of its data (engine/psion_vars.h,
 * docs/data.md). */
extern uint8_t psion_mem[65536] __attribute__((aligned(16)));

/* Parity of a byte: 1 if the number of set bits is even (PF). */
extern const uint8_t psion_parity[256];

/* With -DPSION_ACCESS, every access by the engine is reported (for
 * finding the engine's inputs, see adapter/harness.c). */
#ifdef PSION_ACCESS
void psion_access(uint16_t a, int write);
#define PSION_ACC(a, w) psion_access((a), (w))
#else
#define PSION_ACC(a, w) ((void)0)
#endif

/* With -DPSION_ACCESS_SITES, every access is reported with its size, the
 * value written, and (by the function, which must not be inlined) the
 * call site: for the map of the data (tools/datamap.py, adapter/
 * tracer.c). */
#ifdef PSION_ACCESS_SITES
void psion_access_site(uint16_t a, int write, int size, uint16_t value);
#define PSION_SITE(a, w, n, v) psion_access_site((a), (w), (n), (v))
#else
#define PSION_SITE(a, w, n, v) ((void)0)
#endif

/* The writes of 0 by the engine to the search board (DS:5B00..5BFF): the
 * analysis counts nodes by them, two per node (make lifts the piece from
 * its square, unmake clears the square it went to), as psion-uci does.
 * Counted here while the board is kept in this memory (docs/data.md). */
extern unsigned long long psion_board_zeros;
#define PSION_ZERO(a, v) do { if (!(v) && (uint16_t)((a) - 0x5B00) < 0x100) \
    psion_board_zeros++; } while (0)

/* The UCI program keeps the engine's structures out of this memory (in
 * C objects, engine/views.c): an access to where they were is a fault.
 * The builds compared with Lang's code (PSION_ACCESS) keep them here. */
extern uint8_t psion_moved[65536];
void psion_moved_fault(uint16_t a);
#ifdef PSION_ACCESS
#define PSION_MOVED(a) ((void)0)
#else
#define PSION_MOVED(a) do { if (psion_moved[(uint16_t)(a)]) \
    psion_moved_fault((uint16_t)(a)); } while (0)
#endif

static inline uint8_t psion_rb(uint16_t a)
{
    PSION_MOVED(a);
    PSION_ACC(a, 0);
    PSION_SITE(a, 0, 1, 0);
    return psion_mem[a];
}

static inline uint16_t psion_rw(uint16_t a)
{
    PSION_MOVED(a);
    PSION_MOVED(a + 1);
    PSION_ACC(a, 0);
    PSION_ACC((uint16_t)(a + 1), 0);
    PSION_SITE(a, 0, 2, 0);
    return (uint16_t)(psion_mem[a] | (psion_mem[(uint16_t)(a + 1)] << 8));
}

static inline void psion_wb(uint16_t a, uint8_t v)
{
    PSION_MOVED(a);
    PSION_ACC(a, 1);
    PSION_SITE(a, 1, 1, v);
    psion_mem[a] = v;
    PSION_ZERO(a, v);
}

static inline void psion_ww(uint16_t a, uint16_t v)
{
    PSION_MOVED(a);
    PSION_MOVED(a + 1);
    PSION_ACC(a, 1);
    PSION_ACC((uint16_t)(a + 1), 1);
    PSION_SITE(a, 1, 2, v);
    psion_mem[a] = (uint8_t)v;
    psion_mem[(uint16_t)(a + 1)] = (uint8_t)(v >> 8);
    PSION_ZERO(a, v);
}

#ifdef __cplusplus
}
#endif

#endif
