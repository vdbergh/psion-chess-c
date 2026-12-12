/* Psion's interface data (generated into psion_data.c by
 * tools/gendata.py). Written for this project. */
#ifndef PSION_DATA_H
#define PSION_DATA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct psion_data_run {
    uint16_t offset, size;   /* in the data segment */
    const uint8_t *bytes;
};

/* The non-zero runs of the data segment outside the engine's part; the
 * last has size 0. */
extern const struct psion_data_run psion_ui_runs[];

/* The block of Chess7.ovl that Psion's start-up copies to DS:4038. */
extern const uint16_t psion_chess7_dest, psion_chess7_size;
extern const uint8_t psion_chess7_block[];

#ifdef __cplusplus
}
#endif

#endif
