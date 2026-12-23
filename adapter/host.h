/* The adapter's engine (see host.c). Written for this project. */
#ifndef PSION_HOST_H
#define PSION_HOST_H

#ifdef __cplusplus
extern "C" {
#endif

/* The engine (host_start() makes it). The UCI program has one; the engine's
 * calls out (struct psion_host) are set by uci.cpp. */
extern struct psion_engine *host_engine;

/* Makes the engine and starts a new game (psion_game_...() go on from
 * there). Returns 0 on failure. */
int host_start(void);

#ifdef __cplusplus
}
#endif

#endif
