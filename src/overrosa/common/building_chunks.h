/* The chunks of a building file of version 11 (slice S5b of docs/modular.md): the role (a shop and its label), the named
 * points and the meta pairs. The layout is in docs/modular.md. The code works on memory only and needs no game file. */
#ifndef SR_BUILDING_CHUNKS_H
#define SR_BUILDING_CHUNKS_H

#include <stddef.h>
#include <stdint.h>

#include "chunk_file.h"

#define BUILDING_FILE_VERSION_CHUNKS 11
#define BUILDING_ROLE_KIND_FIRST 9
#define BUILDING_ROLE_KIND_LAST 15
#define BUILDING_ROLE_MAX_ROWS 16
#define BUILDING_ROLE_TITLE_MAX 47
#define BUILDING_ANCHORS_MAX 64
#define BUILDING_META_MAX 32
#define BUILDING_META_VALUE_MAX 256
#define BUILDING_ANCHOR_KINDS 4
#define BUILDING_ANCHOR_RANGE 64.0f
#define BUILDING_CHUNK_ISSUES 4

typedef struct BuildingRole {
    int present;
    int kind;
    int max_rows;
    char label[CHUNK_NAME_MAX + 1];
    char title[BUILDING_ROLE_TITLE_MAX + 1];
} BuildingRole;

typedef struct BuildingAnchor {
    char name[CHUNK_NAME_MAX + 1];
    int kind;
    float pos[3];
    int turn;
} BuildingAnchor;

typedef struct BuildingMeta {
    char key[CHUNK_NAME_MAX + 1];
    char value[BUILDING_META_VALUE_MAX + 1];
} BuildingMeta;

typedef struct BuildingChunks {
    BuildingRole role;
    int anchor_count;
    BuildingAnchor anchors[BUILDING_ANCHORS_MAX];
    int meta_count;
    BuildingMeta meta[BUILDING_META_MAX];
    /* One text for each chunk that was refused. A refused chunk leaves its part empty. */
    int issue_count;
    char issues[BUILDING_CHUNK_ISSUES][96];
} BuildingChunks;

/* Read the trailer that follows the body of a file of version 11. A framing error (a length past the end, a tag twice)
 * refuses the whole trailer. A bad value refuses that chunk only. Every refusal is an issue. Return the number of issues. */
int building_chunks_read(const uint8_t *trailer, size_t size, BuildingChunks *out);

#endif /* SR_BUILDING_CHUNKS_H */
