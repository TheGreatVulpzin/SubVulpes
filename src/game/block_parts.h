/* The parts of a block of version 3 (slice S5b, step 3 of docs/modular.md): the models of the registry that stand in the mesh of
 * a block. The server and the client run the same code, so the collision and the drawing agree. */
#ifndef SR_BLOCK_PARTS_H
#define SR_BLOCK_PARTS_H

#include "block_chunks.h"

/* Add the triangles of each part to the mesh in work (g_tempmesh), with the slot of the part. A part is skipped when its model is
 * not in the registry, when the file is bad (the same check as the host), or when it does not fit in the mesh. Return the number of
 * parts that were added. */
int block_parts_add(const BlockChunks *chunks);

#endif /* SR_BLOCK_PARTS_H */
