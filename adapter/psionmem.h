/* Building the engine's memory from Psion's files (see psionmem.c). Written
 * for this project. */
#ifndef PSION_MEM_H
#define PSION_MEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fills the engine's memory as Psion's start-up leaves it: Chess2.ovl's
 * data segment (the engine's part and Psion's), the block of Chess7.ovl
 * at 4038, and the key letters, from the data in engine/data.c and
 * adapter/psion_data.c. */
void psion_load_memory(void);

#ifdef __cplusplus
}
#endif

#endif
