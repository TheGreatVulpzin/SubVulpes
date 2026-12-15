/* The chunks of a block file of version 3 (slice S5b, step 3 of docs/modular.md): the parts of a block that are models of the
 * registry, and the meta pairs. The layout is in docs/modular.md. The code works on memory only and needs no game file. */
#ifndef SR_BLOCK_CHUNKS_H
#define SR_BLOCK_CHUNKS_H

#include <stddef.h>
#include <stdint.h>

#include "building_chunks.h"
#include "chunk_file.h"

#define BLOCK_FILE_VERSION_CHUNKS 3
#define BLOCK_MESH_PARTS_MAX 64
#define BLOCK_MESH_POSITION_RANGE 16.0f
#define BLOCK_MESH_SCALE_MAX 16.0f
#define BLOCK_MESH_SLOTS 16
#define BLOCK_CHUNK_ISSUES 4
/* The most bytes of the trailer after the boxes. The game reads the file in one buffer of a fixed size. */
#define BLOCK_TRAILER_MAX (32 * 1024)

/* A part of a block: a model of the registry, drawn with one texture slot of the block. The mesh of a block is shared by the
 * server and the client and knows texture slots only, so a part cannot name a texture. A texture of a mod comes in through the
 * material that the building gives to the slot. The triangles of a part take part in the collision, like the other loose
 * triangles of the mesh. The place is in cells of the block. A turn is a number of quarter turns, as for the blocks. */
typedef struct BlockMeshPart {
    char model[CHUNK_KEY_MAX + 1];
    int slot; /* 0 to 15 */
    float pos[3];
    int turn; /* 0 to 3 */
    float scale;
} BlockMeshPart;

typedef struct BlockChunks {
    int part_count;
    BlockMeshPart parts[BLOCK_MESH_PARTS_MAX];
    int meta_count;
    BuildingMeta meta[BUILDING_META_MAX];
    /* One text for each chunk that was refused. A refused chunk leaves its part empty. */
    int issue_count;
    char issues[BLOCK_CHUNK_ISSUES][96];
} BlockChunks;

/* Read the trailer that follows the boxes of a file of version 3. A framing error refuses the whole trailer. A bad value refuses
 * that chunk only. Every refusal is an issue. Return the number of issues. */
int block_chunks_read(const uint8_t *trailer, size_t size, BlockChunks *out);

#endif /* SR_BLOCK_CHUNKS_H */
