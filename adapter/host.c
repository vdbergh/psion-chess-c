/* The host functions: what replaces the engine's calls into Psion's
 * compiled code (the stubs at 3510..361A, see docs/porting/code-map.md).
 * Written for this project. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../engine/psion_engine.h"
#include "host.h"

unsigned long host_polls;
int (*host_poll_hook)(unsigned long poll);
void (*host_make_hook)(uint16_t move);
void (*host_move_hook)(uint16_t move);
void (*host_message_hook)(uint8_t m);
void (*host_notice_hook)(const char *what);

uint8_t psion_host_poll(void)
{
    host_polls++;
    return host_poll_hook ? (uint8_t)host_poll_hook(host_polls) : 0;
}

void psion_host_message(uint8_t m)
{
    if (host_message_hook)
        host_message_hook(m);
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

void psion_fault(uint16_t ip, const char *what)
{
    fprintf(stderr, "engine fault at %04X: %s\n", ip, what);
    /* Not exit(): the UCI program's input thread may hold the lock on
     * stdin, which exit() waits for (as in quit_now() in uci.cpp). */
    fflush(stdout);
    fflush(stderr);
    _exit(2);
}
