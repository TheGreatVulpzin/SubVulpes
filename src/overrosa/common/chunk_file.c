/* A trailer of chunks in a file from a mod. See chunk_file.h. */
#include <math.h>
#include <string.h>

#include "chunk_file.h"

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int chunk_split(const uint8_t *bytes, size_t size, Chunk *out, int max, const char **problem)
{
    size_t at = 0;
    int count = 0, i;
    const char *why = NULL;

    if (bytes == NULL || out == NULL || max <= 0) {
        if (problem != NULL)
            *problem = "no data";
        return -1;
    }
    while (at < size) {
        uint32_t length;

        if (size - at < 8) {
            why = "a chunk header is cut";
            break;
        }
        length = read_u32(bytes + at + 4);
        if (length > size - at - 8) {
            why = "a chunk goes past the end of the file";
            break;
        }
        if (length < 4) {
            why = "a chunk has no version";
            break;
        }
        if (count >= max || count >= CHUNK_MAX) {
            why = "too many chunks";
            break;
        }
        out[count].tag = read_u32(bytes + at);
        out[count].data = bytes + at + 8;
        out[count].length = length;
        for (i = 0; i < count; i++) {
            if (out[i].tag == out[count].tag) {
                why = "a tag comes twice";
                break;
            }
        }
        if (why != NULL)
            break;
        count++;
        at += 8 + (size_t)length;
    }
    if (why != NULL) {
        if (problem != NULL)
            *problem = why;
        return -1;
    }
    return count;
}

const Chunk *chunk_find(const Chunk *chunks, int count, uint32_t tag)
{
    int i;

    for (i = 0; i < count; i++)
        if (chunks[i].tag == tag)
            return &chunks[i];
    return NULL;
}

void chunk_cursor(ChunkCursor *cursor, const Chunk *chunk)
{
    cursor->at = chunk->data;
    cursor->end = chunk->data + chunk->length;
    cursor->bad = 0;
}

static int room(ChunkCursor *cursor, size_t need)
{
    if (cursor->bad || (size_t)(cursor->end - cursor->at) < need) {
        cursor->bad = 1;
        return 0;
    }
    return 1;
}

uint32_t chunk_u32(ChunkCursor *cursor)
{
    uint32_t value;

    if (!room(cursor, 4))
        return 0;
    value = read_u32(cursor->at);
    cursor->at += 4;
    return value;
}

uint32_t chunk_u8(ChunkCursor *cursor)
{
    if (!room(cursor, 1))
        return 0;
    return *cursor->at++;
}

float chunk_f32(ChunkCursor *cursor)
{
    uint32_t bits = chunk_u32(cursor);
    float value;

    memcpy(&value, &bits, sizeof value);
    if (cursor->bad || !isfinite(value)) {
        cursor->bad = 1;
        return 0.0f;
    }
    return value;
}

void chunk_name(ChunkCursor *cursor, char *out, int allow_empty)
{
    uint32_t length = chunk_u8(cursor), i;

    out[0] = 0;
    if (cursor->bad)
        return;
    if (length > CHUNK_NAME_MAX || (length == 0 && !allow_empty) || !room(cursor, length)) {
        cursor->bad = 1;
        return;
    }
    for (i = 0; i < length; i++) {
        char c = (char)cursor->at[i];

        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            cursor->bad = 1;
            return;
        }
        out[i] = c;
    }
    out[length] = 0;
    cursor->at += length;
}

/* A part of a key: the characters of a name of the game (letters, digits, underscore, minus and dot), a dot not at an end, and no
 * two dots. The registry compares keys with no case, so a capital letter is fine. The key is looked up and is never a path. */
static int key_part_ok(const char *part, size_t length)
{
    size_t i;

    if (length == 0 || part[0] == '.' || part[length - 1] == '.')
        return 0;
    for (i = 0; i < length; i++) {
        char c = part[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return 0;
        if (c == '.' && i + 1 < length && part[i + 1] == '.')
            return 0;
    }
    return 1;
}

void chunk_key(ChunkCursor *cursor, char *out)
{
    uint32_t length = chunk_u8(cursor);
    const char *colon;
    size_t first;

    out[0] = 0;
    if (cursor->bad)
        return;
    if (length == 0 || length > CHUNK_KEY_MAX || !room(cursor, length)) {
        cursor->bad = 1;
        return;
    }
    memcpy(out, cursor->at, length);
    out[length] = 0;
    colon = memchr(out, ':', length);
    first = colon != NULL ? (size_t)(colon - out) : length;
    if (!key_part_ok(out, first) || (colon != NULL && (memchr(colon + 1, ':', length - first - 1) != NULL ||
                                                        !key_part_ok(colon + 1, length - first - 1)))) {
        out[0] = 0;
        cursor->bad = 1;
        return;
    }
    cursor->at += length;
}

/* Plain UTF-8: well formed sequences of the shortest form, no surrogate, no control character. */
static int plain_utf8(const uint8_t *s, size_t n)
{
    size_t i = 0;

    while (i < n) {
        uint8_t c = s[i];
        size_t more;
        uint32_t cp;

        if (c < 0x20 || c == 0x7f)
            return 0;
        if (c < 0x80) {
            i++;
            continue;
        }
        if (c >= 0xc2 && c <= 0xdf) {
            more = 1;
            cp = c & 0x1f;
        } else if (c >= 0xe0 && c <= 0xef) {
            more = 2;
            cp = c & 0x0f;
        } else if (c >= 0xf0 && c <= 0xf4) {
            more = 3;
            cp = c & 0x07;
        } else {
            return 0;
        }
        if (n - i - 1 < more)
            return 0;
        for (size_t k = 1; k <= more; k++) {
            if ((s[i + k] & 0xc0) != 0x80)
                return 0;
            cp = (cp << 6) | (s[i + k] & 0x3f);
        }
        if ((more == 2 && (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff))) || (more == 3 && (cp < 0x10000 || cp > 0x10ffff)))
            return 0;
        if (cp >= 0x80 && cp <= 0x9f)
            return 0;
        i += more + 1;
    }
    return 1;
}

void chunk_text(ChunkCursor *cursor, char *out, size_t max)
{
    uint32_t length = 0;

    out[0] = 0;
    if (room(cursor, 2)) {
        length = (uint32_t)cursor->at[0] | ((uint32_t)cursor->at[1] << 8);
        cursor->at += 2;
    }
    if (cursor->bad)
        return;
    if (max > CHUNK_TEXT_MAX)
        max = CHUNK_TEXT_MAX;
    if (length > max || !room(cursor, length) || !plain_utf8(cursor->at, length)) {
        cursor->bad = 1;
        return;
    }
    memcpy(out, cursor->at, length);
    out[length] = 0;
    cursor->at += length;
}

int chunk_ok(const ChunkCursor *cursor)
{
    return !cursor->bad;
}
