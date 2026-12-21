/* The image of Psion's data segment as its start-up leaves it, from the data the
 * port carries (engine/data.c, adapter/psion_data.c, generated from
 * Psion's files by tools/gendata.py). Written for this project. */
#include <string.h>
#include "../engine/psion_engine.h"
#include "psion_data.h"
#include "psionmem.h"

uint8_t psion_image[65536];

void psion_load_memory(void)
{
    static int loaded;
    if (loaded)
        return;
    loaded = 1;
    memset(psion_image, 0, sizeof psion_image);
    /* Chess2.ovl's data segment: Psion's part, then the engine's. */
    for (const struct psion_data_run *r = psion_ui_runs; r->size; r++)
        memcpy(psion_image + r->offset, r->bytes, r->size);
    memcpy(psion_image + psion_engine_data_offset, psion_engine_data,
           psion_engine_data_size);
    /* The block of Chess7.ovl, which Psion's start-up copies to 4038. */
    memcpy(psion_image + psion_chess7_dest, psion_chess7_block,
           psion_chess7_size);
    /* Psion's start-up code also puts its key letters (from that block)
     * into the engine's tables: the key table at 0682 (3-byte entries,
     * key then handler), the set-up keys at 06BF, the piece letters at
     * 06DE and 0358. Found by comparing with a DOSBox dump at the input
     * loop: dest, offset in the block. */
    static const uint16_t letters[][2] = {
        {0x0358, 35}, {0x0359, 34}, {0x035A, 33}, {0x035B, 32},
        {0x035C, 31}, {0x035D, 30}, {0x035E, 39}, {0x0360, 33},
        {0x0361, 31}, {0x0362, 32},
        {0x0682, 10}, {0x0685, 12}, {0x0688, 17}, {0x068B, 26},
        {0x068E, 14}, {0x0691, 42}, {0x0694, 24}, {0x0697, 8},
        {0x069A, 13}, {0x069D, 11}, {0x06A0, 3},  {0x06A3, 18},
        {0x06A6, 22}, {0x06A9, 20}, {0x06AC, 25}, {0x06AF, 27},
        {0x06B2, 21}, {0x06B5, 38}, {0x06B8, 36}, {0x06BB, 37},
        {0x06BF, 9},  {0x06C2, 6},  {0x06C5, 27}, {0x06C8, 19},
        {0x06CB, 11}, {0x06CE, 37}, {0x06D1, 7},  {0x06D4, 8},
        {0x06D7, 16}, {0x06DA, 43},
        {0x06DE, 30}, {0x06DF, 31}, {0x06E0, 32}, {0x06E1, 33},
        {0x06E2, 34}, {0x06E3, 35},
    };
    for (size_t i = 0; i < sizeof letters / sizeof letters[0]; i++)
        psion_image[letters[i][0]] = psion_chess7_block[letters[i][1]];
}
