/* A trailer of chunks in a file from a mod (slice S5b of docs/modular.md): the map formats and later the models.
 *
 * A chunk is a tag of 4 letters, a length in bytes (4 bytes) and the data. All numbers are little endian. The data
 * of a chunk starts with the version of that chunk, so a chunk can grow at its end. A reader skips a tag that it
 * does not know, so a later change adds a tag and not a version of the file. The code works on memory only and needs
 * no game file. Every length is checked against the bytes that remain. */
#ifndef SR_CHUNK_FILE_H
#define SR_CHUNK_FILE_H

#include <stddef.h>
#include <stdint.h>

#define CHUNK_TAG(a, b, c, d) ((uint32_t)(uint8_t)(a) | ((uint32_t)(uint8_t)(b) << 8) | ((uint32_t)(uint8_t)(c) << 16) | ((uint32_t)(uint8_t)(d) << 24))
#define CHUNK_MAX 32
#define CHUNK_NAME_MAX 31
#define CHUNK_TEXT_MAX 256
#define CHUNK_KEY_MAX 63

typedef struct Chunk {
    uint32_t tag;
    const uint8_t *data;
    size_t length;
} Chunk;

/* Split the bytes into chunks. Return the number of chunks, or -1 for a length that goes past the end, a tag that comes
 * twice, an empty chunk (the data holds at least the version) or more than CHUNK_MAX chunks. A tag that the caller does
 * not know stays in the list: the caller ignores it. "problem" gets a short text when the result is -1. */
int chunk_split(const uint8_t *bytes, size_t size, Chunk *out, int max, const char **problem);

/* The chunk with a tag, or NULL. */
const Chunk *chunk_find(const Chunk *chunks, int count, uint32_t tag);

/* A reader over the data of one chunk. A read past the end, or a bad value, sets "bad" and every later read returns 0. */
typedef struct ChunkCursor {
    const uint8_t *at;
    const uint8_t *end;
    int bad;
} ChunkCursor;

void chunk_cursor(ChunkCursor *cursor, const Chunk *chunk);
uint32_t chunk_u32(ChunkCursor *cursor);
uint32_t chunk_u8(ChunkCursor *cursor);
/* A finite float. */
float chunk_f32(ChunkCursor *cursor);
/* A name: a byte of length (1 to CHUNK_NAME_MAX, or 0 when "allow_empty") and the letters a to z, the digits and the
 * underscore. "out" holds CHUNK_NAME_MAX + 1 bytes. */
void chunk_name(ChunkCursor *cursor, char *out, int allow_empty);
/* A key of the registry: a name of the base game, or `<mod id>:<name>`. A byte of length (1 to CHUNK_KEY_MAX), then the
 * letters, digits, underscore, minus and dot (a dot not at the end of a part, and no two dots), with at most one colon that has a part on each side. "out" holds
 * CHUNK_KEY_MAX + 1 bytes. */
void chunk_key(ChunkCursor *cursor, char *out);
/* A text: 2 bytes of length (at most "max", at most CHUNK_TEXT_MAX) and plain UTF-8 with no control character. "out" holds
 * "max" + 1 bytes. */
void chunk_text(ChunkCursor *cursor, char *out, size_t max);
/* 1 when the cursor is at the end of the data and no read failed. A chunk with bytes left over is not wrong: a later
 * version of the chunk may add fields. The caller uses this only to say that a read did not run out. */
int chunk_ok(const ChunkCursor *cursor);

#endif /* SR_CHUNK_FILE_H */
