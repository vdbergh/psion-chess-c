/* Loading Psion's files (see psionfiles.c). Written for this project. */
#ifndef PSION_FILES_H
#define PSION_FILES_H

#include <stddef.h>
#include <stdint.h>

void sha256_hex(const uint8_t *data, size_t len, char out[65]);

/* Fills the engine's memory as Psion's start-up leaves it, as far as
 * it comes from Psion's files: the data segment from Chess2.ovl, and
 * the block of text and key letters from Chess7.ovl. Psion's files are
 * looked up in $PSION_DIR. Returns 0 (with a message) on failure. */
int psion_load_memory(void);

#endif
