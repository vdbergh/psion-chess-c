/* Building the engine's memory from Psion's files (see psionmem.c). Written
 * for this project. */
#ifndef PSION_MEM_H
#define PSION_MEM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void sha256_hex(const uint8_t *data, size_t len, char out[65]);

/* Fills the engine's memory as Psion's start-up leaves it, as far as
 * it comes from Psion's files: the data segment from Chess2.ovl, and
 * the block of text and key letters from Chess7.ovl. Psion's files are
 * looked up in $PSION_DIR. Returns 0 (with a message) on failure. */
int psion_load_memory(void);

/* The directory of Psion's files for psion_load_memory(); without it,
 * $PSION_DIR, or else psion-uci's data directory next to this repository
 * (for the tools). */
void psion_set_dir(const char *dir);

#ifdef __cplusplus
}
#endif

#endif
