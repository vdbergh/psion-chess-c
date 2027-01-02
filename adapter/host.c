/* The adapter's engine, and its fault callback (struct psion_callbacks). Written for this project. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../psion_engine/psion_engine.h"
#include "host.h"

struct psion_engine *host_engine;

int host_start(void)
{
    if (!host_engine)
        host_engine = psion_engine_new(NULL);   /* one engine: no context */
    return host_engine != 0;
}

void host_fault(void *ctx, const char *what)
{
    (void)ctx;
    fprintf(stderr, "engine fault: %s\n", what);
    /* Not exit(): the UCI program's input thread may hold the lock on
     * stdin, which exit() waits for (as in quit_now() in uci.cpp). */
    fflush(stdout);
    fflush(stderr);
    _exit(2);
}
