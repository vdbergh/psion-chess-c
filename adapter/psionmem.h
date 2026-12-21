/* Building the engine's memory from Psion's files (see psionmem.c). Written
 * for this project. */
#ifndef PSION_MEM_H
#define PSION_MEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The image of Psion's data segment as its start-up leaves it, which the
 * engine is loaded from (psion_engine_load()); the adapter reads Psion's
 * texts from it. */
extern uint8_t psion_image[65536];

/* Fills psion_image once (then it is constant): Chess2.ovl's data segment (the engine's part and
 * Psion's), the block of Chess7.ovl at 4038, and the key letters, from
 * the data in engine/data.c and adapter/psion_data.c. */
void psion_load_memory(void);

#ifdef __cplusplus
}
#endif

#endif
