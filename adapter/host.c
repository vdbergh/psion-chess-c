/* The adapter's engine, and psion_fault(), the engine's one call out that
 * is not set per engine (psion_engine.h). Written for this project. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../psion_engine/psion_engine.h"
#include "host.h"

struct psion_engine *host_engine;

int host_start(void)
{
    if (!host_engine)
        host_engine = psion_engine_new();
    if (!host_engine)
        return 0;
    psion_game_start(host_engine);
    return 1;
}

void psion_fault(const char *what)
{
    fprintf(stderr, "engine fault: %s\n", what);
    /* Not exit(): the UCI program's input thread may hold the lock on
     * stdin, which exit() waits for (as in quit_now() in uci.cpp). */
    fflush(stdout);
    fflush(stderr);
    _exit(2);
}
