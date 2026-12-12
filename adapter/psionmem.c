/* Loading Psion's files: Chess2.ovl (the engine's data segment) and
 * Chess7.ovl (Psion's text and key letters, which Psion's start-up code
 * copies to 4038). Each file is checked against its SHA-256 first.
 * Written for this project. */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../machine/machine.h"
#include "psionmem.h"

/* SHA-256 (FIPS 180-4). */
static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
    0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(uint32_t h[8], const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, hh;
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 |
               (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3];
    e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) +
                      ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) +
                      ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void sha256_hex(const uint8_t *data, size_t len, char out[65])
{
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t buf[128];
    size_t i;
    for (i = 0; i + 64 <= len; i += 64)
        sha256_block(h, data + i);
    size_t rest = len - i;
    memset(buf, 0, sizeof buf);
    memcpy(buf, data + i, rest);
    buf[rest] = 0x80;
    size_t n = rest < 56 ? 64 : 128;
    uint64_t bits = (uint64_t)len * 8;
    for (int k = 0; k < 8; k++)
        buf[n - 1 - k] = (uint8_t)(bits >> (8 * k));
    sha256_block(h, buf);
    if (n == 128)
        sha256_block(h, buf + 64);
    for (int k = 0; k < 8; k++)
        sprintf(out + 8 * k, "%08x", h[k]);
}

static const char *psion_dir;

void psion_set_dir(const char *dir)
{
    psion_dir = dir;
}

static const char *find_dir(void)
{
    const char *env = getenv("PSION_DIR");
    if (psion_dir)
        return psion_dir;
    return env ? env : "../PSION/psion-uci/data";
}

/* Reads the file `name` (any case) from the Psion directory and checks
 * its SHA-256. Returns a malloc'ed buffer, or NULL with a message. */
static uint8_t *read_checked(const char *name, const char *sha, size_t *len)
{
    const char *dir = find_dir();
    char path[4096];
    DIR *d = opendir(dir);
    struct dirent *e;
    path[0] = 0;
    if (!d) {
        fprintf(stderr, "cannot open the Psion directory %s (set PSION_DIR)\n", dir);
        return NULL;
    }
    while ((e = readdir(d))) {
        if (strcasecmp(e->d_name, name) == 0) {
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            break;
        }
    }
    closedir(d);
    if (!path[0]) {
        fprintf(stderr, "%s not found in %s\n", name, dir);
        return NULL;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n > 0 ? (size_t)n : 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(buf);
        fprintf(stderr, "cannot read %s\n", path);
        return NULL;
    }
    fclose(f);
    char hex[65];
    sha256_hex(buf, (size_t)n, hex);
    if (strcmp(hex, sha) != 0) {
        fprintf(stderr, "%s: wrong SHA-256\n", path);
        free(buf);
        return NULL;
    }
    *len = (size_t)n;
    return buf;
}

#define CHESS2_SHA "37b735722a51b54ac2201a4e2d7f18addc1ca7591399fe82d7298b60e5e27950"
#define CHESS7_SHA "a1f1a0c506ef0df74cf3bbcd68b93b32aa3631d1d9a8712ce6b170545e00991d"

/* Chess2.ovl: an MZ image whose header is 0x20 paragraphs; in memory
 * the data segment is the image from 9B80 on (see tools/extract.py).
 * Chess7.ovl: the block at file offset 000C, 0796 bytes, which Psion's
 * start-up copies to DS:4038. */
#define CHESS2_HEADER 0x200
#define CHESS2_DATA 0x9B80
#define CHESS7_BLOCK 0x000C
#define CHESS7_LEN 0x0796
#define CHESS7_DEST 0x4038

int psion_load_memory(void)
{
    size_t n2, n7;
    uint8_t *c2 = read_checked("Chess2.ovl", CHESS2_SHA, &n2);
    uint8_t *c7 = read_checked("Chess7.ovl", CHESS7_SHA, &n7);
    if (!c2 || !c7) {
        free(c2);
        free(c7);
        return 0;
    }
    memset(psion_mem, 0, sizeof psion_mem);
    size_t data_len = n2 - CHESS2_HEADER - CHESS2_DATA;
    memcpy(psion_mem, c2 + CHESS2_HEADER + CHESS2_DATA, data_len);
    memcpy(psion_mem + CHESS7_DEST, c7 + CHESS7_BLOCK, CHESS7_LEN);
    /* Psion's start-up code also puts its key letters (from the same
     * block) into the engine's tables: the key table at 0682 (3-byte
     * entries, key then handler), the set-up keys at 06BF, the piece
     * letters at 06DE and 0358. Found by comparing with a DOSBox dump at
     * the input loop: dest, offset in the block. */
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
        psion_mem[letters[i][0]] = c7[CHESS7_BLOCK + letters[i][1]];
    free(c2);
    free(c7);
    return 1;
}
