/* The chunks of a building file of version 11. See building_chunks.h. */
#include <stdio.h>
#include <string.h>

#include "building_chunks.h"

#define CHUNK_VERSION 1

static void issue(BuildingChunks *out, const char *text)
{
    if (out->issue_count < BUILDING_CHUNK_ISSUES)
        snprintf(out->issues[out->issue_count], sizeof out->issues[0], "%s", text);
    out->issue_count++;
}

static void read_role(const Chunk *chunk, BuildingChunks *out)
{
    ChunkCursor cursor;
    BuildingRole role;

    memset(&role, 0, sizeof role);
    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "ROLE: a version that this reader does not know");
        return;
    }
    role.kind = (int)chunk_u32(&cursor);
    role.max_rows = (int)chunk_u32(&cursor);
    chunk_name(&cursor, role.label, 1);
    chunk_text(&cursor, role.title, BUILDING_ROLE_TITLE_MAX);
    if (!chunk_ok(&cursor) || role.kind < BUILDING_ROLE_KIND_FIRST || role.kind > BUILDING_ROLE_KIND_LAST ||
        role.max_rows < 0 || role.max_rows > BUILDING_ROLE_MAX_ROWS) {
        issue(out, "ROLE: a value is out of range, or the chunk is cut");
        return;
    }
    role.present = 1;
    out->role = role;
}

static void read_anchors(const Chunk *chunk, BuildingChunks *out)
{
    ChunkCursor cursor;
    BuildingAnchor list[BUILDING_ANCHORS_MAX];
    uint32_t count, i, k, j;

    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "ANCH: a version that this reader does not know");
        return;
    }
    count = chunk_u32(&cursor);
    if (!chunk_ok(&cursor) || count > BUILDING_ANCHORS_MAX) {
        issue(out, "ANCH: more than 64 points, or the chunk is cut");
        return;
    }
    for (i = 0; i < count; i++) {
        BuildingAnchor *a = &list[i];

        chunk_name(&cursor, a->name, 0);
        a->kind = (int)chunk_u8(&cursor);
        for (k = 0; k < 3; k++)
            a->pos[k] = chunk_f32(&cursor);
        a->turn = (int)chunk_u8(&cursor);
        if (!chunk_ok(&cursor) || a->kind >= BUILDING_ANCHOR_KINDS || a->turn > 3) {
            issue(out, "ANCH: a point has a bad name, kind, place or turn, or the chunk is cut");
            return;
        }
        for (k = 0; k < 3; k++)
            if (a->pos[k] < 0.0f || a->pos[k] > BUILDING_ANCHOR_RANGE) {
                issue(out, "ANCH: a point is outside 0 to 64 cells");
                return;
            }
        for (j = 0; j < i; j++)
            if (strcmp(list[j].name, a->name) == 0) {
                issue(out, "ANCH: a name comes twice");
                return;
            }
    }
    memcpy(out->anchors, list, (size_t)count * sizeof list[0]);
    out->anchor_count = (int)count;
}

static void read_meta(const Chunk *chunk, BuildingChunks *out)
{
    ChunkCursor cursor;
    BuildingMeta list[BUILDING_META_MAX];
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
    memcpy(out->meta, list, (size_t)count * sizeof list[0]);
    out->meta_count = (int)count;
}

int building_chunks_read(const uint8_t *trailer, size_t size, BuildingChunks *out)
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
    if ((found = chunk_find(chunks, count, CHUNK_TAG('R', 'O', 'L', 'E'))) != NULL)
        read_role(found, out);
    if ((found = chunk_find(chunks, count, CHUNK_TAG('A', 'N', 'C', 'H'))) != NULL)
        read_anchors(found, out);
    if ((found = chunk_find(chunks, count, CHUNK_TAG('M', 'E', 'T', 'A'))) != NULL)
        read_meta(found, out);
    return out->issue_count;
}
