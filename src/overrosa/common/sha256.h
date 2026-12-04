/* SHA-256 (FIPS 180-4). It has no dependency on the rest of the game. See sha256.c. */
#ifndef SR_SHA256_H
#define SR_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct Sha256 {
    uint32_t state[8];
    uint64_t bytes;
    uint8_t block[64];
    size_t used;
} Sha256;

void sha256_start(Sha256 *hash);
void sha256_add(Sha256 *hash, const void *data, size_t length);
void sha256_finish(Sha256 *hash, uint8_t digest[32]);

/* The digest as 64 lower case hex digits and a final 0. */
void sha256_hex(const uint8_t digest[32], char text[65]);

/* The hash of a buffer, as hex text. */
void sha256_buffer(const void *data, size_t length, char text[65]);

#endif /* SR_SHA256_H */
