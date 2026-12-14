/* The tracer of the engine's accesses to its data segment, for the map of
 * the data (tools/datamap.py, docs/data.md). Written for this project.
 *
 * Built into the program with -DPSION_ACCESS_SITES (make datamap): every
 * read and write by the engine (machine/machine.h) is reported to
 * psion_access_site(), which keeps, when $PSION_DATAMAP names a file:
 *
 *   - each (call site, address, read or write, size) with its count;
 *   - for each read byte, the call site of the last write to it (0: the
 *     value of the start-up image): the flow of a value from its writer
 *     to its reader, with its count;
 *   - per address, the smallest and largest value written (bytes and
 *     words apart).
 *
 * psion_tracer_dump() writes them to that file (the program calls it
 * when it quits). Call sites are return addresses, as offsets from the
 * start of the executable, for addr2line.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "../machine/machine.h"
#include "tracer.h"

extern char __executable_start;

#define ABITS 23
#define ASIZE (1u << ABITS)
#define FBITS 22
#define FSIZE (1u << FBITS)

static int on = -1;
static const char *path;

/* The accesses: key = site << 20 | address << 4 | write << 2 | size. */
static uint64_t *akey;
static uint32_t *acount;

/* The flows: key = reader site << 16 | address, and the writer's site. */
static uint64_t *fkey;
static uint64_t *fwriter;
static uint32_t *fcount;

static uint64_t last_writer[65536];
static uint16_t vmin[2][65536], vmax[2][65536];
static uint8_t vseen[2][65536];

static void start(void)
{
    path = getenv("PSION_DATAMAP");
    on = path != NULL;
    if (!on)
        return;
    akey = calloc(ASIZE, sizeof *akey);
    acount = calloc(ASIZE, sizeof *acount);
    fkey = calloc(FSIZE, sizeof *fkey);
    fwriter = calloc(FSIZE, sizeof *fwriter);
    fcount = calloc(FSIZE, sizeof *fcount);
    if (!akey || !acount || !fkey || !fwriter || !fcount) {
        fprintf(stderr, "tracer: out of memory\n");
        on = 0;
    }
}

static uint64_t mix(uint64_t k, unsigned bits)
{
    return (k * 0x9E3779B97F4A7C15ull) >> (64 - bits);
}

__attribute__((noinline))
void psion_access_site(uint16_t a, int write, int size, uint16_t value)
{
    if (on < 0)
        start();
    if (!on)
        return;
    uint64_t site = (uint64_t)((uintptr_t)__builtin_return_address(0) -
                               (uintptr_t)&__executable_start);
    uint64_t k = site << 20 | (uint64_t)a << 4 | (uint64_t)(write != 0) << 2 |
                 (uint64_t)size;
    uint64_t h = mix(k, ABITS);
    while (akey[h] && akey[h] != k)
        h = (h + 1) & (ASIZE - 1);
    akey[h] = k;
    acount[h]++;
    if (write) {
        int s = size - 1;
        if (!vseen[s][a] || value < vmin[s][a])
            vmin[s][a] = value;
        if (!vseen[s][a] || value > vmax[s][a])
            vmax[s][a] = value;
        vseen[s][a] = 1;
    }
    for (int b = 0; b < size; b++) {
        uint16_t x = (uint16_t)(a + b);
        if (write) {
            last_writer[x] = site;
            continue;
        }
        uint64_t fk = site << 16 | x, w = last_writer[x];
        uint64_t g = mix(fk ^ (w * 0x9E37ull), FBITS);
        while (fkey[g] && !(fkey[g] == fk && fwriter[g] == w))
            g = (g + 1) & (FSIZE - 1);
        fkey[g] = fk;
        fwriter[g] = w;
        fcount[g]++;
    }
}

void psion_tracer_dump(void)
{
    if (on <= 0)
        return;
    /* $PSION_DATAMAP_APPEND: add to the file (several processes, e.g.
     * the integration tests, into one trace). */
    FILE *f = fopen(path, getenv("PSION_DATAMAP_APPEND") ? "a" : "w");
    if (!f) {
        perror(path);
        return;
    }
    /* a SITE ADDRESS WRITE SIZE COUNT */
    for (uint32_t i = 0; i < ASIZE; i++)
        if (akey[i])
            fprintf(f, "a %llx %04x %d %d %u\n",
                    (unsigned long long)(akey[i] >> 20),
                    (unsigned)(akey[i] >> 4 & 0xFFFF),
                    (int)(akey[i] >> 2 & 1), (int)(akey[i] & 3), acount[i]);
    /* f ADDRESS WRITER READER COUNT */
    for (uint32_t i = 0; i < FSIZE; i++)
        if (fkey[i])
            fprintf(f, "f %04x %llx %llx %u\n", (unsigned)(fkey[i] & 0xFFFF),
                    (unsigned long long)fwriter[i],
                    (unsigned long long)(fkey[i] >> 16), fcount[i]);
    /* v SIZE ADDRESS MIN MAX */
    for (int s = 0; s < 2; s++)
        for (int a = 0; a < 65536; a++)
            if (vseen[s][a])
                fprintf(f, "v %d %04x %04x %04x\n", s + 1, a, vmin[s][a],
                        vmax[s][a]);
    fclose(f);
}
