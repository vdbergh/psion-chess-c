/* The host functions: the engine's calls out (psion_engine.h), the poll
 * and the stops, and the hooks the adapter sets for them.
 * Written for this project. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../psion_engine/psion_engine.h"
#include "host.h"

unsigned long host_polls;
void (*host_poll_hook)(unsigned long poll);
void (*host_make_hook)(uint16_t move);
void (*host_move_hook)(uint16_t move);
void (*host_notice_hook)(const char *what);

void psion_host_poll(void)
{
    host_polls++;
    if (host_poll_hook)
        host_poll_hook(host_polls);
}

void psion_trace_make(uint16_t move)
{
    if (host_make_hook)
        host_make_hook(move);
}

void psion_trace_move(uint16_t move)
{
    if (host_move_hook)
        host_move_hook(move);
}

void psion_notice(const char *what)
{
    if (host_notice_hook)
        host_notice_hook(what);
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
