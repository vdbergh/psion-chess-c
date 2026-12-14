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
extern uint8_t psion_mem[65536];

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

/* With -DPSION_WATCH, every write by the engine to DS:5A67..7161 is
 * reported after it is done (for the adapter's analysis: the iteration
 * counter, the search board, the ply counter, the root window and the
 * line Psion copies for its display; see adapter/watch.cpp). size is 1
 * or 2. */
#define PSION_WATCH_LO 0x5A67
#define PSION_WATCH_HI 0x7162
#ifdef PSION_WATCH
void psion_watch(uint16_t a, unsigned size);
/* The part of the watch's state that changes memory, saved and restored
 * around the lifted run of the check of a hand-written routine (make
 * handcheck), so that both runs see the same. */
void psion_watch_save(void);
void psion_watch_restore(void);
#define PSION_WAT(a, n) do { if ((uint16_t)((a) - PSION_WATCH_LO) < \
    PSION_WATCH_HI - PSION_WATCH_LO) psion_watch((a), (n)); } while (0)
#else
#define PSION_WAT(a, n) ((void)0)
#endif

static inline uint8_t psion_rb(uint16_t a)
{
    PSION_ACC(a, 0);
    PSION_SITE(a, 0, 1, 0);
    return psion_mem[a];
}

static inline uint16_t psion_rw(uint16_t a)
{
    PSION_ACC(a, 0);
    PSION_ACC((uint16_t)(a + 1), 0);
    PSION_SITE(a, 0, 2, 0);
    return (uint16_t)(psion_mem[a] | (psion_mem[(uint16_t)(a + 1)] << 8));
}

static inline void psion_wb(uint16_t a, uint8_t v)
{
    PSION_ACC(a, 1);
    PSION_SITE(a, 1, 1, v);
    psion_mem[a] = v;
    PSION_WAT(a, 1);
}

static inline void psion_ww(uint16_t a, uint16_t v)
{
    PSION_ACC(a, 1);
    PSION_ACC((uint16_t)(a + 1), 1);
    PSION_SITE(a, 1, 2, v);
    psion_mem[a] = (uint8_t)v;
    psion_mem[(uint16_t)(a + 1)] = (uint8_t)(v >> 8);
    PSION_WAT(a, 2);
}

#ifdef __cplusplus
}
#endif

#endif
