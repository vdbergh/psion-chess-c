/* The model of the 8086 that the lifted engine runs on (see machine.h).
 * Written for this project; contains nothing from Psion Chess. */
#include "machine.h"

uint8_t psion_mem[65536] __attribute__((aligned(16)));
uint8_t psion_moved[65536];
unsigned long long psion_board_zeros;

#define P2(n) n, n ^ 1, n ^ 1, n
#define P4(n) P2(n), P2(n ^ 1), P2(n ^ 1), P2(n)
#define P6(n) P4(n), P4(n ^ 1), P4(n ^ 1), P4(n)
const uint8_t psion_parity[256] = {
    P6(1), P6(0), P6(0), P6(1)
};
