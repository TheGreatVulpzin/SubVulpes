/* The chunks of a city file of version 7. See city_chunks.h. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "city_chunks.h"

#define CHUNK_VERSION 1

static void issue(CityChunks *out, const char *text)
{
    if (out->issue_count < CITY_CHUNK_ISSUES)
        snprintf(out->issues[out->issue_count], sizeof out->issues[0], "%s", text);
    out->issue_count++;
}

/* A place of the map: three finite numbers from 0 to CITY_POSITION_RANGE. */
static int position_ok(const float pos[3])
{
    int k;

    for (k = 0; k < 3; k++)
        if (!(pos[k] >= 0.0f && pos[k] <= CITY_POSITION_RANGE))
            return 0;
    return 1;
}

static int heading_ok(float heading)
{
    return fabsf(heading) <= CITY_HEADING_RANGE;
}

static void read_roles(const Chunk *chunk, uint32_t num_buildings, CityChunks *out)
{
    ChunkCursor cursor;
    CityRole *list = out->roles;
    uint32_t count, i, j;

    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "ROLE: a version that this reader does not know");
        return;
    }
    count = chunk_u32(&cursor);
    if (!chunk_ok(&cursor) || count > CITY_ROLES_MAX) {
        issue(out, "ROLE: more than 256 roles, or the chunk is cut");
        return;
    }
    for (i = 0; i < count; i++) {
        CityRole *r = &list[i];

        r->building = chunk_u32(&cursor);
        r->kind = (int)chunk_u32(&cursor);
        r->max_rows = (int)chunk_u32(&cursor);
        chunk_name(&cursor, r->label, 1);
        chunk_text(&cursor, r->title, BUILDING_ROLE_TITLE_MAX);
        if (!chunk_ok(&cursor) || r->building >= num_buildings || r->kind < BUILDING_ROLE_KIND_FIRST ||
            r->kind > BUILDING_ROLE_KIND_LAST || r->max_rows < 0 || r->max_rows > BUILDING_ROLE_MAX_ROWS) {
            issue(out, "ROLE: a role has a bad building, kind, row count, label or title, or the chunk is cut");
            return;
        }
        for (j = 0; j < i; j++)
            if (list[j].building == r->building) {
                issue(out, "ROLE: a building has two roles");
                return;
            }
    }
    out->role_count = (int)count;
}

static void read_places(const Chunk *chunk, CityChunks *out)
{
    ChunkCursor cursor;
    CityPlace *list = out->places;
    uint32_t count, i;
    int k;

    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "PLCE: a version that this reader does not know");
        return;
    }
    count = chunk_u32(&cursor);
    if (!chunk_ok(&cursor) || count > CITY_PLACES_MAX) {
        issue(out, "PLCE: more than 256 objects, or the chunk is cut");
        return;
    }
    for (i = 0; i < count; i++) {
        CityPlace *p = &list[i];

        chunk_key(&cursor, p->key);
        for (k = 0; k < 3; k++)
            p->pos[k] = chunk_f32(&cursor);
        p->heading = chunk_f32(&cursor);
        p->state = chunk_u32(&cursor);
        if (!chunk_ok(&cursor) || !position_ok(p->pos) || !heading_ok(p->heading)) {
            issue(out, "PLCE: an object has a bad key, place or turn, or the chunk is cut");
            return;
        }
    }
    out->place_count = (int)count;
}

static void read_spawns(const Chunk *chunk, CityChunks *out)
{
    ChunkCursor cursor;
    CitySpawn *list = out->spawns;
    uint32_t count, i;
    int k;

    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "SPWN: a version that this reader does not know");
        return;
    }
    count = chunk_u32(&cursor);
    if (!chunk_ok(&cursor) || count > CITY_SPAWNS_MAX) {
        issue(out, "SPWN: more than 256 points, or the chunk is cut");
        return;
    }
    for (i = 0; i < count; i++) {
        CitySpawn *s = &list[i];

        chunk_name(&cursor, s->name, 0);
        s->kind = (int)chunk_u8(&cursor);
        for (k = 0; k < 3; k++)
            s->pos[k] = chunk_f32(&cursor);
        s->heading = chunk_f32(&cursor);
        if (!chunk_ok(&cursor) || s->kind >= CITY_SPAWN_KINDS || !position_ok(s->pos) || !heading_ok(s->heading)) {
            issue(out, "SPWN: a point has a bad name, kind, place or turn, or the chunk is cut");
            return;
        }
    }
    out->spawn_count = (int)count;
}

static void read_meta(const Chunk *chunk, CityChunks *out)
{
    ChunkCursor cursor;
    BuildingMeta list[CITY_META_MAX];
    uint32_t count, i, j;

    chunk_cursor(&cursor, chunk);
    if (chunk_u32(&cursor) != CHUNK_VERSION) {
        issue(out, "META: a version that this reader does not know");
        return;
    }
    count = chunk_u32(&cursor);
    if (!chunk_ok(&cursor) || count > CITY_META_MAX) {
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

int city_chunks_read(const uint8_t *trailer, size_t size, uint32_t num_buildings, CityChunks *out)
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
        read_roles(found, num_buildings, out);
    if ((found = chunk_find(chunks, count, CHUNK_TAG('P', 'L', 'C', 'E'))) != NULL)
        read_places(found, out);
    if ((found = chunk_find(chunks, count, CHUNK_TAG('S', 'P', 'W', 'N'))) != NULL)
        read_spawns(found, out);
    if ((found = chunk_find(chunks, count, CHUNK_TAG('M', 'E', 'T', 'A'))) != NULL)
        read_meta(found, out);
    return out->issue_count;
}

const CityRole *city_chunks_role(const CityChunks *chunks, uint32_t building)
{
    int i;

    for (i = 0; i < chunks->role_count; i++)
        if (chunks->roles[i].building == building)
            return &chunks->roles[i];
    return NULL;
}

int city_chunks_spawn_count(const CityChunks *chunks, const char *name)
{
    int i, count = 0;

    for (i = 0; i < chunks->spawn_count; i++)
        if (strcmp(chunks->spawns[i].name, name) == 0)
            count++;
    return count;
}

const CitySpawn *city_chunks_spawn(const CityChunks *chunks, const char *name, int index)
{
    int i;

    for (i = 0; i < chunks->spawn_count; i++)
        if (strcmp(chunks->spawns[i].name, name) == 0 && index-- == 0)
            return &chunks->spawns[i];
    return NULL;
}
