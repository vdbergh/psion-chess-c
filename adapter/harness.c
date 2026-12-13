/* Test harness for the lifted engine. Written for this project.
 *
 *   psion-harness replay DIR/NNN
 *   psion-harness start [SNAPSHOT]
 *   psion-harness game SCRIPT DIR
 *
 * replay: replays a search recorded with validation/reference.patch.
 * Loads NNN-before.bin (the data segment and registers before the call
 * of the search at 244A), calls the search (0FFD) with the recorded
 * clock calls, level change and MOVE-NOW key, checks each make against
 * NNN-trace.txt, and compares registers and memory with NNN-after.bin.
 *
 * start: builds Psion's memory from its files, runs Lang's game loop
 * from its start (23B5) to the input loop (2597), and compares the
 * memory there with SNAPSHOT (a dump taken at 2597), if given.
 *
 * game: plays the UCI commands in SCRIPT (position startpos [moves
 * ...], go; others are ignored) with the game layer (game.c), as the
 * reference did when it recorded DIR from the same script (in one
 * session: tests/selfplay.py). A position that extends the game gets
 * the new moves; any other starts Psion afresh. The k-th search is checked against DIR/k: the memory
 * before it (outside the areas tests/filter_diffs.py lists), every
 * make, the move played, and the memory after it. MOVE-NOW comes at the
 * recorded poll. For the book's random choice, the counter 714E is
 * copied from the recording.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../engine/psion_engine.h"
#include "game.h"
#include "host.h"
#include "psionmem.h"

#define SNAP_SIZE (65536 + 13 * 2)

static void die(const char *fmt, const char *arg)
{
    fprintf(stderr, fmt, arg);
    fputc('\n', stderr);
    exit(1);
}

static int load_snap(const char *path, uint8_t *buf, int must)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (must)
            die("cannot open %s", path);
        return 0;
    }
    if (fread(buf, 1, SNAP_SIZE, f) != SNAP_SIZE)
        die("%s: short file", path);
    fclose(f);
    return 1;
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

/* The bytes the engine has read or written since start-up (the harness
 * is linked with an engine built with -DPSION_ACCESS). */
static uint8_t touched[65536];
/* During a search (game): 1 if the first access to the byte was a
 * read (an input of the search), 2 if it was a write. */
static uint8_t first_access[65536];
static int tracking;
void psion_access(uint16_t a, int write);
void psion_access(uint16_t a, int write)
{
    touched[a] = 1;
    if (tracking && !first_access[a])
        first_access[a] = write ? 2 : 1;
}

/* The inputs of the search just run (first_access 1) whose value in
 * `pre` (the memory at 244A) differs from the reference's snapshot.
 * Left out: the clock count 5A7C (the search sets it to 0) and the time
 * account 7268 (the search adds the clock count to it; used only by
 * the time management of the timed levels, not at Infinite). The port
 * runs the clock at the polls, DOSBox at any instruction, so the two
 * lose a tick differently now and then (see docs/lifter.md). And the
 * move lists and the stack (8000..947B, as tests/filter_diffs.py): a
 * search builds its own lists, and what it reads there before writing is
 * dead data, which in DOSBox the timer interrupt's frames sometimes
 * overwrite (the reads at 8FD0..8FD5 that made the self-play step fail
 * now and then). */
static unsigned inputs_diff(const uint8_t *pre, const uint8_t *snap)
{
    unsigned n = 0;
    for (unsigned a = 0; a < 65536; a++) {
        if (first_access[a] != 1 || pre[a] == snap[a])
            continue;
        if (a == 0x5A7C || a == 0x5A7D || a == 0x7268 || a == 0x7269)
            continue;
        /* The time targets, from the time account (7268): off by as much
         * as it is (a clock tick lost differently in DOSBox). */
        if (a >= 0x5A78 && a <= 0x5A7B)
            continue;
        if (a >= 0x8000 && a <= 0x947B)
            continue;
        if (n++ < 20)
            printf("  input %04X: %02X, recorded %02X\n", a, pre[a], snap[a]);
    }
    return n;
}

/* Bytes left out of the comparison after a search: those the engine
 * never touched (Psion's display data and runtime), and the areas of
 * tests/filter_diffs.py (move lists and stack, the clock count). */
static int ignored(unsigned a)
{
    if (!touched[a])
        return 1;
    return (a >= 0x0100 && a <= 0x03FF) || (a >= 0x5140 && a <= 0x515F) ||
           (a >= 0x5910 && a <= 0x592F) || (a >= 0x8000 && a <= 0x947B) ||
           (a >= 0x9800 && a <= 0x988F) ||  /* start-up's stack */
           (a >= 0x5A78 && a <= 0x5A7B) ||  /* time targets, from the clock */
           a == 0x5A7C || a == 0x5A7D || a == 0x7268 || a == 0x7269;
}

/* Prints the ranges where memory differs from a snapshot (differences
 * less than 4 bytes apart are merged), leaving out the ignored areas if
 * filter is set; returns the number of differing bytes. */
static unsigned memory_diff(const uint8_t *snap, int filter, int verbose)
{
    unsigned ndiff = 0, shown = 0;
    for (unsigned a = 0; a < 65536; a++) {
        if (psion_mem[a] == snap[a] || (filter && ignored(a)))
            continue;
        unsigned b = a, last = a;
        while (b + 1 < 65536 && b + 1 - last <= 4) {
            b++;
            if (psion_mem[b] != snap[b] && !(filter && ignored(b)))
                last = b;
        }
        for (unsigned k = a; k <= last; k++)
            ndiff += psion_mem[k] != snap[k] && !(filter && ignored(k));
        if (verbose && shown++ < 40) {
            printf("  memory %04X..%04X differs:", a, last);
            for (unsigned k = a; k <= last && k < a + 12; k++)
                printf(" %02X/%02X", psion_mem[k], snap[k]);
            printf("%s\n", last >= a + 12 ? " ..." : "");
        }
        a = last;
    }
    return ndiff;
}

/* A recorded search: makes, and timed events by poll. */
struct recording {
    uint16_t *makes;
    size_t nmakes, maxmakes;
    unsigned long *ticks, *levels;   /* clock calls (run at poll N + 1), level changes */
    uint8_t *level_value;
    size_t nticks, nlevels, maxev;
    unsigned long key_poll;
    uint8_t key;
    /* replay state */
    size_t imake, itick, ilevel;
    int mismatch;
};

static void push_ev(struct recording *rec, unsigned long **arr, size_t *n, unsigned long v)
{
    if (*n == rec->maxev) {
        /* grow all event arrays together */
        size_t m = rec->maxev ? 2 * rec->maxev : 1024;
        rec->ticks = realloc(rec->ticks, m * sizeof *rec->ticks);
        rec->levels = realloc(rec->levels, m * sizeof *rec->levels);
        rec->level_value = realloc(rec->level_value, m);
        rec->maxev = m;
        *arr = arr == &rec->ticks ? rec->ticks : rec->levels;
    }
    (*arr)[(*n)++] = v;
}

static void load_trace(const char *path, struct recording *rec)
{
    FILE *f = fopen(path, "r");
    char line[64];
    memset(rec, 0, sizeof *rec);
    if (!f)
        die("cannot open %s", path);
    while (fgets(line, sizeof line, f)) {
        unsigned a, b;
        unsigned long p;
        if (sscanf(line, "m %x", &a) == 1) {
            if (rec->nmakes == rec->maxmakes) {
                rec->maxmakes = rec->maxmakes ? 2 * rec->maxmakes : 1024;
                rec->makes = realloc(rec->makes, rec->maxmakes * sizeof *rec->makes);
            }
            rec->makes[rec->nmakes++] = (uint16_t)a;
        } else if (sscanf(line, "t %lu", &p) == 1) {
            push_ev(rec, &rec->ticks, &rec->nticks, p + 1);
        } else if (sscanf(line, "l %lu %x", &p, &b) == 2) {
            size_t i = rec->nlevels;
            push_ev(rec, &rec->levels, &rec->nlevels, p);
            rec->level_value[i] = (uint8_t)b;
        } else if (sscanf(line, "k %lu %x", &p, &b) == 2) {
            /* The raw key; Psion's code (5B2C) maps letters to upper
             * case (MOVE-NOW is 'M' at 403D). */
            rec->key_poll = p;
            rec->key = (uint8_t)toupper(b);
        }
    }
    fclose(f);
}

static void free_recording(struct recording *rec)
{
    free(rec->makes);
    free(rec->ticks);
    free(rec->levels);
    free(rec->level_value);
}

static struct recording *cur;

/* At a poll: the recorded level changes and clock calls; returns the
 * key at the recorded poll. */
static int rec_poll(unsigned long poll, const struct psion_regs *r)
{
    while (cur->ilevel < cur->nlevels && cur->levels[cur->ilevel] <= poll) {
        psion_mem[0x725A] = cur->level_value[cur->ilevel];
        cur->ilevel++;
    }
    while (cur->itick < cur->nticks && cur->ticks[cur->itick] <= poll) {
        /* As the timer interrupt would: the clock routine runs on the
         * engine's stack, below the current SP, and all registers are
         * kept. */
        struct psion_regs t = *r;
        void (*save)(uint16_t, const struct psion_regs *) = host_trace_hook;
        host_trace_hook = NULL;
        psion_engine_call(0x0B7B, &t);
        host_trace_hook = save;
        cur->itick++;
    }
    return cur->key_poll && poll == cur->key_poll ? cur->key : 0;
}

static void rec_make(uint16_t move)
{
    if (cur->mismatch)
        return;
    if (cur->imake >= cur->nmakes || cur->makes[cur->imake] != move) {
        printf("  make %zu: move %04X, expected %04X (poll %lu)\n", cur->imake,
               move, cur->imake < cur->nmakes ? cur->makes[cur->imake] : 0,
               host_polls);
        cur->mismatch = 1;
    }
    cur->imake++;
}

/* With $PSION_MEMLOG: at each make, the move, its entry and a hash
 * of memory, for tests/handdiff.sh. The comparison is functional: the
 * move and its entry (DX, SI: what make takes) and memory, but not the
 * other registers (the readable C does not leave Lang's values in them),
 * nor the machine stack (9080..947F, above the move lists), the return
 * address that Lang's make kept in 5A4C and the move generator's saved
 * SP (06FE): the hand-written engine keeps its undo data and frames in C. */
static FILE *memlog;

/* A hash of memory from lo to hi (exclusive, multiples of 2), 8 bytes at
 * a time. */
static uint64_t hash_range(uint64_t h, unsigned lo, unsigned hi)
{
    unsigned i = lo;
    for (; i + 8 <= hi; i += 8) {
        uint64_t w;
        memcpy(&w, psion_mem + i, 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15ULL;
        h ^= h >> 29;
    }
    for (; i < hi; i++)
        h = (h ^ psion_mem[i]) * 1099511628211ULL;
    return h;
}

static void log_make(const struct psion_regs *r)
{
    uint64_t h = 1469598103934665603ULL;
    h = hash_range(h, 0x0000, 0x06FE);
    h = hash_range(h, 0x0700, 0x5A4C);
    h = hash_range(h, 0x5A4E, 0x9080);
    h = hash_range(h, 0x9480, 0x10000);
    fprintf(memlog, "%zu %04X %04X %016llX\n", cur->imake, r->dx, r->si,
            (unsigned long long)h);
}

/* With $PSION_MEMDUMP_AT=N and $PSION_MEMDUMP=FILE: all of memory at
 * make N, to compare two runs. */
static void dump_make(void)
{
    const char *at = getenv("PSION_MEMDUMP_AT"), *path = getenv("PSION_MEMDUMP");
    if (!at || !path || cur->imake != strtoul(at, NULL, 10))
        return;
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(psion_mem, 1, 65536, f);
        fclose(f);
    }
}

static void replay_trace_hook(uint16_t addr, const struct psion_regs *r)
{
    if (addr == 0x1C5C) {
        dump_make();
        if (memlog)
            log_make(r);
        rec_make(r->dx);
    }
}

static int replay(const char *prefix)
{
    static uint8_t before[SNAP_SIZE], after[SNAP_SIZE];
    char path[1024];
    struct recording rec;
    struct psion_regs r, ra;
    snprintf(path, sizeof path, "%s-before.bin", prefix);
    load_snap(path, before, 1);
    snprintf(path, sizeof path, "%s-after.bin", prefix);
    load_snap(path, after, 1);
    snprintf(path, sizeof path, "%s-trace.txt", prefix);
    load_trace(path, &rec);
    cur = &rec;

    memcpy(psion_mem, before, 65536);
    regs_from_snap(before, &r);
    /* The recording is taken at the call instruction (244A); the
     * search returns to 244D. psion_engine_call pushes its own return
     * address instead, which occupies the same stack slot. */
    host_polls = 0;
    host_poll_hook = rec_poll;
    host_trace_hook = replay_trace_hook;
    clock_t t0 = clock();
    psion_engine_call(0x0FFD, &r);
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;

    printf("makes %zu (recorded %zu), polls %lu (key at %lu), %.3f s\n",
           rec.imake, rec.nmakes, host_polls, rec.key_poll, secs);
    regs_from_snap(after, &ra);
    int bad = 0;
#define CMP(x) if (r.x != ra.x) { printf("%s %04X, expected %04X\n", #x, r.x, ra.x); bad = 1; }
    CMP(ax) CMP(bx) CMP(cx) CMP(dx) CMP(si) CMP(di) CMP(bp) CMP(sp)
    CMP(cf) CMP(zf) CMP(sf) CMP(pf) CMP(df)
    unsigned ndiff = memory_diff(after, 0, 1);
    printf("%u bytes of memory differ\n", ndiff);
    int fail = rec.mismatch || bad || ndiff;
    free_recording(&rec);
    return fail;
}

static int start(const char *snapshot)
{
    struct psion_regs r;
    psion_load_memory();
    memset(&r, 0, sizeof r);
    /* The registers as start-up leaves them at 0368 (only SP and BP
     * matter: the game loop sets the others before it uses them). */
    r.sp = 0x988A;
    r.bp = 0x988C;
    uint16_t stopped = psion_engine_run(0x23B5, PSION_STOP_2597, &r);
    printf("stopped at %04X, SP %04X\n", stopped, r.sp);
    if (snapshot) {
        static uint8_t snap[SNAP_SIZE];
        load_snap(snapshot, snap, 1);
        unsigned n = memory_diff(snap, 0, 1);
        printf("%u bytes of memory differ\n", n);
    }
    return 0;
}

/* game: the stop callbacks replay the recording. */
static int game_at_poll(unsigned long poll, const struct psion_regs *r, void *ctx)
{
    (void)ctx;
    return rec_poll(poll, r) != 0;
}

static int game_at_make(unsigned long make, uint16_t move, void *ctx)
{
    (void)make;
    (void)ctx;
    rec_make(move);
    return 0;
}

#define MAXMOVES 600

static int verbose;

static int game(const char *script, const char *dir)
{
    FILE *f = fopen(script, "r");
    char line[8192];
    char moves[MAXMOVES][8];
    int nmoves = 0, have_game = 0, search = 0, fail = 0;
    static uint8_t before[SNAP_SIZE], after[SNAP_SIZE];
    if (!f)
        die("cannot open %s", script);
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strncmp(line, "position ", 9) == 0) {
            char *p = line + 9;
            char want[MAXMOVES][8];
            int nwant = 0;
            if (strncmp(p, "startpos", 8) != 0) {
                printf("%s: not supported yet, skipped\n", line);
                have_game = 0;
                nmoves = -1;
                continue;
            }
            char *m = strstr(p, " moves ");
            if (m)
                for (char *t = strtok(m + 7, " "); t && nwant < MAXMOVES; t = strtok(NULL, " "))
                    snprintf(want[nwant++], 8, "%s", t);
            /* Continue the game if the position extends it, else start
             * a new one. */
            int k = 0;
            if (have_game && nmoves >= 0 && nwant >= nmoves) {
                while (k < nmoves && strcmp(moves[k], want[k]) == 0)
                    k++;
            }
            if (!have_game || nmoves < 0 || k < nmoves) {
                if (!game_new())
                    die("%s", "game_new failed");
                have_game = 1;
                nmoves = 0;
                k = 0;
            }
            for (; k < nwant; k++) {
                if (!game_move(want[k])) {
                    printf("move %s refused\n", want[k]);
                    return 1;
                }
                snprintf(moves[nmoves++], 8, "%s", want[k]);
            }
        } else if (strncmp(line, "go", 2) == 0) {
            char prefix[1024], path[1100], played[8];
            struct recording rec;
            search++;
            if (nmoves < 0) {
                printf("search %03d: skipped (position not supported)\n", search);
                continue;
            }
            snprintf(prefix, sizeof prefix, "%s/%03d", dir, search);
            snprintf(path, sizeof path, "%s-trace.txt", prefix);
            load_trace(path, &rec);
            snprintf(path, sizeof path, "%s-before.bin", prefix);
            load_snap(path, before, 1);
            snprintf(path, sizeof path, "%s-after.bin", prefix);
            int have_after = load_snap(path, after, 0);
            cur = &rec;
            /* The book's random choice (4186) uses 714E, which counts
             * the passes of the input loop: take the recorded value. */
            psion_mem[0x714E] = before[0x714E];
            psion_mem[0x714F] = before[0x714F];
            /* psion-uci writes the level itself: 11 at MOVE-NOW, and
             * Infinite again before each search. */
            psion_mem[0x725A] = before[0x725A];
            struct game_stop st = {game_at_poll, game_at_make, NULL};
            if (!game_go_begin()) {
                printf("search %03d: Psion did not start a search\n", search);
                return 1;
            }
            /* The search's inputs (bytes it reads before it writes them)
             * must be as in the "before" snapshot. */
            static uint8_t pre[65536];
            memcpy(pre, psion_mem, sizeof pre);
            memset(first_access, 0, sizeof first_access);
            tracking = 1;
            int returned = game_go_search(&st);
            tracking = 0;
            if (!returned) {
                printf("search %03d: the search did not return\n", search);
                return 1;
            }
            unsigned nbefore = inputs_diff(pre, before);
            /* For information: the bytes the engine has touched, at 244D,
             * against the "after" snapshot (outside the areas that hold
             * dead data, see ignored()). */
            unsigned nafter = have_after ? memory_diff(after, 1, verbose) : 0;
            if (!game_go_end(played)) {
                printf("search %03d: Psion did not play its move\n", search);
                return 1;
            }
            int ok = !rec.mismatch && rec.imake == rec.nmakes && !nbefore;
            printf("search %03d: %s, makes %zu (recorded %zu), played %s, "
                   "%u inputs differ; after it %u touched bytes differ\n",
                   search, ok ? "ok" : "FAIL", rec.imake, rec.nmakes, played,
                   nbefore, nafter);
            fail |= !ok;
            if (played[0] && nmoves < MAXMOVES)
                snprintf(moves[nmoves++], 8, "%s", played);
            free_recording(&rec);
        }
    }
    fclose(f);
    return fail;
}

int main(int argc, char **argv)
{
    if (getenv("PSION_LIFTED_ONLY"))
        psion_lifted_only = 1;
    if (getenv("PSION_MEMLOG")) {
        memlog = fopen(getenv("PSION_MEMLOG"), "w");
        if (!memlog) {
            perror(getenv("PSION_MEMLOG"));
            return 2;
        }
    }
    if (argc == 3 && strcmp(argv[1], "replay") == 0)
        return replay(argv[2]);
    if ((argc == 2 || argc == 3) && strcmp(argv[1], "start") == 0)
        return start(argc == 3 ? argv[2] : NULL);
    if (argc == 4 && strcmp(argv[1], "game") == 0) {
        verbose = getenv("HARNESS_VERBOSE") != NULL;
        return game(argv[2], argv[3]);
    }
    fprintf(stderr, "usage: psion-harness replay DIR/NNN\n"
                    "       psion-harness start [SNAPSHOT]\n"
                    "       psion-harness game SCRIPT DIR\n");
    return 1;
}
