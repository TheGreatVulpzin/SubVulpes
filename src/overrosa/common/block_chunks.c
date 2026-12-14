/* The chunks of a block file of version 3. See block_chunks.h. */
#include <stdio.h>
#include <string.h>

#include "block_chunks.h"

#define CHUNK_VERSION 1

static void issue(BlockChunks *out, const char *text)
{
    if (out->issue_count < BLOCK_CHUNK_ISSUES)
        snprintf(out->issues[out->issue_count], sizeof out->issues[0], "%s", text);
    out->issue_count++;
}

/* A part: the model key, the texture slot, the place, the turn and the scale. */
static void read_mesh(const Chunk *chunk, BlockChunks *out)
{
    ChunkCursor cursor;
    BlockMeshPart *list = out->parts;
    uint32_t count, i;
    int k;

    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "MESH: a version that this reader does not know");
        return;
    }
    count = chunk_u32(&cursor);
    if (!chunk_ok(&cursor) || count > BLOCK_MESH_PARTS_MAX) {
        issue(out, "MESH: more than 64 parts, or the chunk is cut");
        return;
    }
    for (i = 0; i < count; i++) {
        BlockMeshPart *p = &list[i];

        chunk_key(&cursor, p->model);
        p->slot = (int)chunk_u8(&cursor);
        for (k = 0; k < 3; k++)
            p->pos[k] = chunk_f32(&cursor);
        p->turn = (int)chunk_u8(&cursor);
        p->scale = chunk_f32(&cursor);
        if (!chunk_ok(&cursor) || p->slot >= BLOCK_MESH_SLOTS || p->turn > 3 ||
            !(p->scale > 0.0f && p->scale <= BLOCK_MESH_SCALE_MAX)) {
            issue(out, "MESH: a part has a bad key, slot, place, turn or scale, or the chunk is cut");
            return;
        }
        for (k = 0; k < 3; k++)
            if (!(p->pos[k] >= 0.0f && p->pos[k] <= BLOCK_MESH_POSITION_RANGE)) {
                issue(out, "MESH: a part is outside 0 to 16 cells");
                return;
            }
    }
    out->part_count = (int)count;
}

static void read_meta(const Chunk *chunk, BlockChunks *out)
{
    ChunkCursor cursor;
    BuildingMeta *list = out->meta;
    uint32_t count, i, j;

    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "META: a version that this reader does not know");
        return;
    }
    count = chunk_u32(&cursor);
    if (!chunk_ok(&cursor) || count > BUILDING_META_MAX) {
        issue(out, "META: more than 32 pairs, or the chunk is cut");
        return;
    }
    for (i = 0; i < count; i++) {
        chunk_name(&cursor, list[i].key, 0);
        chunk_text(&cursor, list[i].value, BUILDING_META_VALUE_MAX);
        if (!chunk_ok(&cursor)) {
            issue(out, "META: a pair has a bad key or text, or the chunk is cut");
            return;
        }
        for (j = 0; j < i; j++)
            if (strcmp(list[j].key, list[i].key) == 0) {
                issue(out, "META: a key comes twice");
                return;
            }
    }
    out->meta_count = (int)count;
}

int block_chunks_read(const uint8_t *trailer, size_t size, BlockChunks *out)
{
    Chunk chunks[CHUNK_MAX];
    const Chunk *found;
    const char *why = NULL;
    int count;

    memset(out, 0, sizeof *out);
    if (size == 0)
        return 0;
    count = chunk_split(trailer, size, chunks, CHUNK_MAX, &why);
    if (count < 0) {
        char text[96];

        snprintf(text, sizeof text, "the chunks: %s", why != NULL ? why : "bad data");
        issue(out, text);
        return out->issue_count;
    }
    if ((found = chunk_find(chunks, count, CHUNK_TAG('M', 'E', 'S', 'H'))) != NULL)
        read_mesh(found, out);
    if ((found = chunk_find(chunks, count, CHUNK_TAG('M', 'E', 'T', 'A'))) != NULL)
        read_meta(found, out);
    return out->issue_count;
}
