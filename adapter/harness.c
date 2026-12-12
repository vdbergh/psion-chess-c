/* Test harness for the lifted engine. Written for this project.
 *
 *   psion-harness replay DIR/NNN
 *
 * replays a search recorded with validation/reference.patch: loads
 * NNN-before.bin (the data segment and registers before the call of
 * the search at 244A), calls the search (0FFD) with the MOVE-NOW key at
 * the poll where it came in the recording, checks each make against
 * NNN-trace.txt, and compares the data segment and registers after the
 * search with NNN-after.bin.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../engine/psion_engine.h"
#include "host.h"

#define SNAP_SIZE (65536 + 13 * 2)

static uint16_t *makes;
static size_t nmakes, maxmakes, imake;
static int mismatch;

/* Timed events of the recording, by poll: clock calls (0B7B, after
 * poll N, so run at poll N + 1) and level changes (seen at poll N). */
#define MAXEV 100000
static unsigned long ticks[MAXEV], levels[MAXEV];
static uint8_t level_value[MAXEV];
static size_t nticks, itick, nlevels, ilevel;

static void die(const char *fmt, const char *arg)
{
    fprintf(stderr, fmt, arg);
    fputc('\n', stderr);
    exit(1);
}

static void load_snap(const char *path, uint8_t *buf)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        die("cannot open %s", path);
    if (fread(buf, 1, SNAP_SIZE, f) != SNAP_SIZE)
        die("%s: short file", path);
    fclose(f);
}

static uint16_t snap_reg(const uint8_t *buf, int i)
{
    return (uint16_t)(buf[65536 + 2 * i] | (buf[65536 + 2 * i + 1] << 8));
}

static void regs_from_snap(const uint8_t *buf, struct psion_regs *r)
{
    uint16_t fl = snap_reg(buf, 11);
    r->ax = snap_reg(buf, 0); r->bx = snap_reg(buf, 1);
    r->cx = snap_reg(buf, 2); r->dx = snap_reg(buf, 3);
    r->si = snap_reg(buf, 4); r->di = snap_reg(buf, 5);
    r->bp = snap_reg(buf, 6); r->sp = snap_reg(buf, 7);
    r->cf = fl & 1; r->pf = (fl >> 2) & 1; r->zf = (fl >> 6) & 1;
    r->sf = (fl >> 7) & 1; r->df = (fl >> 10) & 1;
    if (snap_reg(buf, 8) != snap_reg(buf, 9) || snap_reg(buf, 8) != snap_reg(buf, 10))
        die("%s", "snapshot: DS, ES and SS differ");
}

static void load_trace(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[64];
    if (!f)
        die("cannot open %s", path);
    while (fgets(line, sizeof line, f)) {
        unsigned a, b;
        unsigned long p;
        if (sscanf(line, "m %x", &a) == 1) {
            if (nmakes == maxmakes) {
                maxmakes = maxmakes ? 2 * maxmakes : 1024;
                makes = realloc(makes, maxmakes * sizeof *makes);
            }
            makes[nmakes++] = (uint16_t)a;
        } else if (sscanf(line, "t %lu", &p) == 1) {
            if (nticks < MAXEV)
                ticks[nticks++] = p + 1;
        } else if (sscanf(line, "l %lu %x", &p, &b) == 2) {
            if (nlevels < MAXEV) {
                level_value[nlevels] = (uint8_t)b;
                levels[nlevels++] = p;
            }
        } else if (sscanf(line, "k %lu %x", &p, &b) == 2) {
            /* The raw key; Psion's code (5B2C) maps letters to upper
             * case (MOVE-NOW is 'M' at 403D). */
            host_key_poll = p;
            host_key = (uint8_t)toupper(b);
        }
    }
    fclose(f);
}

void psion_trace(uint16_t addr, const struct psion_regs *r)
{
    if (addr != 0x1C5C || mismatch)
        return;
    if (imake >= nmakes || makes[imake] != r->dx) {
        fprintf(stderr, "make %zu: move %04X, expected %04X (poll %lu)\n",
                imake, r->dx, imake < nmakes ? makes[imake] : 0, host_polls);
        mismatch = 1;
    }
    imake++;
}

static void poll_hook(unsigned long poll, const struct psion_regs *r)
{
    while (ilevel < nlevels && levels[ilevel] <= poll)
        psion_mem[0x725A] = level_value[ilevel++];
    while (itick < nticks && ticks[itick] <= poll) {
        /* As the timer interrupt would: the clock routine runs on the
         * engine's stack, below the current SP, and all registers are
         * kept. */
        struct psion_regs t = *r;
        psion_engine_call(0x0B7B, &t);
        itick++;
    }
}

static int replay(const char *prefix)
{
    static uint8_t before[SNAP_SIZE], after[SNAP_SIZE];
    char path[1024];
    struct psion_regs r, ra;
    snprintf(path, sizeof path, "%s-before.bin", prefix);
    load_snap(path, before);
    snprintf(path, sizeof path, "%s-after.bin", prefix);
    load_snap(path, after);
    snprintf(path, sizeof path, "%s-trace.txt", prefix);
    load_trace(path);

    memcpy(psion_mem, before, 65536);
    regs_from_snap(before, &r);
    /* The recording is taken at the call instruction (244A); the
     * search returns to 244D. psion_engine_call pushes its own return
     * address instead, which occupies the same stack slot. */
    host_poll_hook = poll_hook;
    clock_t t0 = clock();
    psion_engine_call(0x0FFD, &r);
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;

    printf("makes %zu (recorded %zu), polls %lu (key at %lu), %.3f s\n",
           imake, nmakes, host_polls, host_key_poll, secs);
    regs_from_snap(after, &ra);
    int bad = 0;
#define CMP(x) if (r.x != ra.x) { printf("%s %04X, expected %04X\n", #x, r.x, ra.x); bad = 1; }
    CMP(ax) CMP(bx) CMP(cx) CMP(dx) CMP(si) CMP(di) CMP(bp) CMP(sp)
    CMP(cf) CMP(zf) CMP(sf) CMP(pf) CMP(df)
    /* Differences in the data segment, as ranges. */
    unsigned ndiff = 0;
    for (unsigned a = 0; a < 65536; a++) {
        if (psion_mem[a] == after[a])
            continue;
        unsigned b = a;
        while (b + 1 < 65536 && psion_mem[b + 1] != after[b + 1])
            b++;
        if (ndiff < 40)
            printf("memory %04X..%04X differs (first: %02X, expected %02X)\n",
                   a, b, psion_mem[a], after[a]);
        ndiff += b - a + 1;
        a = b;
    }
    printf("%u bytes of memory differ\n", ndiff);
    return (mismatch || bad || ndiff) ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "replay") == 0)
        return replay(argv[2]);
    fprintf(stderr, "usage: psion-harness replay DIR/NNN\n");
    return 1;
}
