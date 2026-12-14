#include "map_check.h"

#include <stdlib.h>
#include <string.h>

#include "block_chunks.h"
#include "building_chunks.h"
#include "city_chunks.h"

/* A cursor over the bytes of a file. A read past the end sets "bad" and gives 0. */
typedef struct Cursor {
    const uint8_t *data;
    size_t size;
    size_t at;
    int bad;
} Cursor;

static uint32_t take(Cursor *cursor)
{
    uint32_t value;

    if (cursor->bad || cursor->size - cursor->at < 4) {
        cursor->bad = 1;
        return 0;
    }
    value = (uint32_t)cursor->data[cursor->at] | (uint32_t)cursor->data[cursor->at + 1] << 8 |
            (uint32_t)cursor->data[cursor->at + 2] << 16 | (uint32_t)cursor->data[cursor->at + 3] << 24;
    cursor->at += 4;
    return value;
}

static uint16_t take16(Cursor *cursor)
{
    uint16_t value;

    if (cursor->bad || cursor->size - cursor->at < 2) {
        cursor->bad = 1;
        return 0;
    }
    value = (uint16_t)(cursor->data[cursor->at] | cursor->data[cursor->at + 1] << 8);
    cursor->at += 2;
    return value;
}

static const uint8_t *take_bytes(Cursor *cursor, size_t count)
{
    const uint8_t *at;

    if (cursor->bad || cursor->size - cursor->at < count) {
        cursor->bad = 1;
        return NULL;
    }
    at = cursor->data + cursor->at;
    cursor->at += count;
    return at;
}

/* A float is finite when its exponent is not all ones. */
static int finite_bits(uint32_t bits)
{
    return (bits & 0x7f800000u) != 0x7f800000u;
}

/* ---- blocks ---- */

enum { BLOCK_MAX_SIZE = 16, BLOCK_MAX_STEPS = 64, BLOCK_SLOTS = 16, BLOCK_MAX_SURFACES = 1024, BLOCK_MAX_BOXES = 1024 };

const char *map_check_block(const uint8_t *file, size_t size)
{
    Cursor cursor = {file, size, 0, 0};
    uint32_t version, count, i, k;

    if (file == NULL)
        return "the block file is empty";
    version = take(&cursor);
    if (cursor.bad || version - 1u >= 3u)
        return "the block file has a version that is not 1, 2 or 3";
    /* The size, then floor, ceiling and four wall values, then the number of surfaces. */
    for (i = 0; i < 3; i++)
        if (take(&cursor) - 1u >= BLOCK_MAX_SIZE)
            return "the block has a size outside 1 to 16 cells";
    for (i = 0; i < 6; i++)
        take(&cursor);
    count = take(&cursor);
    if (cursor.bad)
        return "the block file is cut";
    if (count > BLOCK_MAX_SURFACES)
        return "the block has more than 1024 surfaces";
    for (i = 0; i < count; i++) {
        uint32_t tu = take(&cursor), nu = take(&cursor), tv = take(&cursor), nv = take(&cursor), slot = take(&cursor);

        take(&cursor);
        if (cursor.bad)
            return "the block file is cut";
        if (tu - 1u >= 3u || tv - 1u >= 3u || nu - 1u >= BLOCK_MAX_STEPS || nv - 1u >= BLOCK_MAX_STEPS || slot >= BLOCK_SLOTS)
            return "a surface of the block has a degree, a step count or a texture slot out of range";
        for (k = 0; k < 16 * 5; k++)
            if (!finite_bits(take(&cursor)) && !cursor.bad)
                return "a number of the block is not finite";
        if (cursor.bad)
            return "the block file is cut";
    }
    if (version > 1) {
        count = take(&cursor);
        if (cursor.bad)
            return "the block file is cut";
        if (count > BLOCK_MAX_BOXES)
            return "the block has more than 1024 boxes";
        for (i = 0; i < count; i++) {
            for (k = 0; k < 24; k++)
                if (!finite_bits(take(&cursor)) && !cursor.bad)
                    return "a number of the block is not finite";
            for (k = 0; k < 6; k++)
                if (take(&cursor) >= BLOCK_SLOTS && !cursor.bad)
                    return "a box of the block has a texture slot out of range";
            take(&cursor);
            if (cursor.bad)
                return "the block file is cut";
        }
    }
    /* Versions 1 and 2 end with the boxes, and the reader of the game ignores what follows. Version 3 holds chunks there (slice
     * S5b). A bad chunk is a problem here, and the reader drops that chunk. */
    if (version == BLOCK_FILE_VERSION_CHUNKS) {
        BlockChunks *chunks;
        int issues;

        if (cursor.size - cursor.at > BLOCK_TRAILER_MAX)
            return "the chunks of the block are larger than 32 KB";
        chunks = malloc(sizeof *chunks);
        if (chunks == NULL)
            return "no memory to check the chunks of the block";
        issues = block_chunks_read(cursor.data + cursor.at, cursor.size - cursor.at, chunks);
        free(chunks);
        if (issues > 0)
            return "the block file has a bad chunk: the framing, or a value of MESH or META";
    }
    return NULL;
}

/* ---- buildings ---- */

enum { BUILDING_MAX_SIDE = 63, BUILDING_MAX_NAMES = 256, BUILDING_NAME_SIZE = 64, BUILDING_AREAS = 16, AREA_INTS = 6 };

/* A block word is zero, the floor slab, or a block of the list of the file: bit 31 set, bits 29 and 30 clear, two
 * rotation bits at 24, and a list number below the list size. */
static int block_word_ok(uint32_t word, uint32_t num_blocks, uint32_t extra)
{
    if (word == 0 || word == extra)
        return 1;
    return (word & 0xfcfffc00u) == 0x80000000u && (word & 0x3ffu) < num_blocks;
}

const char *map_check_building(const uint8_t *file, size_t size)
{
    Cursor cursor = {file, size, 0, 0};
    uint32_t version, size_x, size_z, floors, num_materials, num_blocks, f, r, c, i;

    if (file == NULL)
        return "the building file is empty";
    version = take(&cursor);
    if (cursor.bad || version - 6u > 5u)
        return "the building file has a version that is not 6 to 11";
    take_bytes(&cursor, BUILDING_NAME_SIZE);
    size_x = take(&cursor);
    size_z = take(&cursor);
    floors = take(&cursor);
    if (cursor.bad)
        return "the building file is cut";
    if (size_x > BUILDING_MAX_SIDE || size_z > BUILDING_MAX_SIDE || floors > BUILDING_MAX_SIDE)
        return "the building is larger than 63 in one axis";
    num_materials = take(&cursor);
    if (cursor.bad || num_materials > BUILDING_MAX_NAMES)
        return "the building has more than 256 materials, or the file is cut";
    take_bytes(&cursor, (size_t)num_materials * BUILDING_NAME_SIZE);
    num_blocks = take(&cursor);
    if (cursor.bad || num_blocks > BUILDING_MAX_NAMES)
        return "the building has more than 256 blocks, or the file is cut";
    take_bytes(&cursor, (size_t)num_blocks * BUILDING_NAME_SIZE);
    if (cursor.bad)
        return "the building file is cut";
    for (f = 0; f < floors; f++)
        for (r = 0; r <= size_z; r++)
            for (c = 0; c <= size_x; c++) {
                uint32_t outer = take(&cursor), inner = take(&cursor), bit18 = 0, row, column, bit16, guard = 0;

                if (version > 6)
                    bit18 = take(&cursor);
                row = take(&cursor);
                column = take(&cursor);
                bit16 = take(&cursor);
                for (i = 0; i < 16; i++)
                    take16(&cursor);
                take(&cursor);
                take(&cursor);
                if (version > 9) {
                    guard = take(&cursor);
                    take(&cursor);
                }
                if (cursor.bad)
                    return "the building file is cut: a cell is missing";
                if (!block_word_ok(outer, num_blocks, 0x40000000u) || !block_word_ok(inner, num_blocks, 0xffffu) ||
                    bit18 >= 16 || row >= 16 || column >= 16 || bit16 >= 2 || guard >= 5)
                    return "a cell of the building has a block word or a value that is out of range";
            }
    if (version > 8)
        take_bytes(&cursor, (size_t)BUILDING_AREAS * AREA_INTS * 4);
    if (cursor.bad)
        return "the building file is cut: the areas are missing";
    /* The old versions end with the areas, and the readers of the game ignore what follows. Version 11 holds chunks there
     * (slice S5b). This check is stricter than the reader: a bad chunk is a problem here, and the reader drops that chunk. */
    if (version == BUILDING_FILE_VERSION_CHUNKS) {
        BuildingChunks chunks;

        if (building_chunks_read(cursor.data + cursor.at, cursor.size - cursor.at, &chunks) > 0)
            return "the building file has a bad chunk: the framing, or a value of ROLE, ANCH or META";
    }
    return NULL;
}

/* ---- the city ---- */

enum { CITY_INTERSECTION_SIZE = 12, CITY_STREET_SIZE = 52, CITY_STREET_NAME = 32, CITY_TILES = 0x100000,
       CITY_BUILDING_SIZE = 80, CITY_BUILDING_NAME = 64, CITY_MAX_INTERSECTIONS = 1024, CITY_MAX_STREETS = 512,
       CITY_MAX_BUILDINGS = 1024 };

const char *map_check_city(const uint8_t *file, size_t size)
{
    Cursor cursor = {file, size, 0, 0};
    uint32_t version, num_intersections, num_streets, num_buildings, i;
    const uint8_t *streets;

    if (file == NULL)
        return "the city file is empty";
    version = take(&cursor);
    if (cursor.bad || (version != 6 && version != CITY_FILE_VERSION_CHUNKS))
        return "the city file has a version that is not 6 or 7";
    num_intersections = take(&cursor);
    if (cursor.bad || num_intersections > CITY_MAX_INTERSECTIONS)
        return "the city has more than 1024 intersections, or the file is cut";
    take_bytes(&cursor, (size_t)num_intersections * CITY_INTERSECTION_SIZE);
    num_streets = take(&cursor);
    if (cursor.bad || num_streets > CITY_MAX_STREETS)
        return "the city has more than 512 streets, or the file is cut";
    streets = take_bytes(&cursor, (size_t)num_streets * CITY_STREET_SIZE);
    take_bytes(&cursor, CITY_TILES);
    num_buildings = take(&cursor);
    if (cursor.bad || num_buildings > CITY_MAX_BUILDINGS)
        return "the city has more than 1024 buildings, or the file is cut";
    /* Version 6 ends with the buildings. Version 7 holds chunks after them (slice S5b). */
    if (version == 6 ? (size_t)num_buildings * CITY_BUILDING_SIZE != size - cursor.at
                     : (size_t)num_buildings * CITY_BUILDING_SIZE > size - cursor.at)
        return "the size of the city file does not fit its counts";
    for (i = 0; i < num_streets; i++) {
        const uint8_t *street = streets + (size_t)i * CITY_STREET_SIZE;
        Cursor part = {street, CITY_STREET_SIZE, 0, 0};
        uint32_t a = take(&part), b = take(&part);

        if (a >= num_intersections || b >= num_intersections)
            return "a street of the city joins an intersection that does not exist";
        if (memchr(street + 20, 0, CITY_STREET_NAME) == NULL)
            return "the name of a street has no end";
    }
    for (i = 0; i < num_buildings; i++) {
        const uint8_t *building = file + cursor.at + (size_t)i * CITY_BUILDING_SIZE;
        Cursor part = {building + CITY_BUILDING_NAME, CITY_BUILDING_SIZE - CITY_BUILDING_NAME, 0, 0};
        uint32_t turns;

        take(&part);
        take(&part);
        take(&part);
        turns = take(&part);
        if (turns > 3)
            return "a building of the city is turned more than 3 times";
        if (memchr(building, 0, CITY_BUILDING_NAME) == NULL)
            return "the name of a building of the city has no end";
    }
    /* Like the building check, this one is stricter than the reader: a bad chunk is a problem here, and the game drops it. */
    if (version == CITY_FILE_VERSION_CHUNKS) {
        size_t trailer = cursor.at + (size_t)num_buildings * CITY_BUILDING_SIZE;
        CityChunks *chunks = malloc(sizeof *chunks);
        int issues;

        if (size - trailer > CITY_TRAILER_MAX)
            return "the chunks of the city are larger than 128 KB";
        if (chunks == NULL)
            return "no memory to check the chunks of the city";
        issues = city_chunks_read(file + trailer, size - trailer, num_buildings, chunks);
        free(chunks);
        if (issues > 0)
            return "the city file has a bad chunk: the framing, or a value of ROLE, PLCE, SPWN or META";
    }
    return NULL;
}
