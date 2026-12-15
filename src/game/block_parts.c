/* The parts of a block of version 3. See block_parts.h. */
#include "block_parts.h"

#include <math.h>
#include <string.h>

#include "asset_core.h"
#include "assets.h"
#include "files.h"
#include "media_check.h"
#include "sr_os.h"
#include "sr_runtime.h"
#include "sr_types.h"

#define g_tempmesh sr_data_tempmesh

#define MESH_VERTS ((int)(sizeof ((TempMesh *)0)->verts / sizeof ((TempMesh *)0)->verts[0]))
#define MESH_TRIS ((int)(sizeof ((TempMesh *)0)->tris / sizeof ((TempMesh *)0)->tris[0]))

static float read_float(const uint8_t *bytes)
{
    float value;

    memcpy(&value, bytes, sizeof value);
    return value;
}

static int32_t read_int(const uint8_t *bytes)
{
    int32_t value;

    memcpy(&value, bytes, sizeof value);
    return value;
}

/* Turn a vector "turns" quarter turns about the Y axis, as area_block_rotatesurface does for a block: x becomes -z and z becomes x. */
static vec3 turn(vec3 v, int turns)
{
    while (turns-- > 0) {
        float x = v.x;

        v.x = -v.z;
        v.z = x;
    }
    return v;
}

static vec3 read_vec(const uint8_t *bytes)
{
    vec3 v;

    v.x = read_float(bytes);
    v.y = read_float(bytes + 4);
    v.z = read_float(bytes + 8);
    return v;
}

/* A vertex of the mesh is shared by the triangles that use the same vertex of the model with the same texture coordinates and a smooth normal,
 * so a model of many triangles needs far fewer than 3 vertices for each triangle. The table is open addressing and is cleared for each part. */
enum { SHARE_SIZE = 65536 };

typedef struct SharedVertex {
    int corner;
    float u, v;
    int vertex;
} SharedVertex;

static SharedVertex shared[SHARE_SIZE];

static uint32_t share_slot(int corner, float u, float v)
{
    uint32_t bu, bv;

    memcpy(&bu, &u, sizeof bu);
    memcpy(&bv, &v, sizeof bv);
    return ((uint32_t)corner * 2654435761u ^ bu * 40503u ^ bv * 2246822519u) & (SHARE_SIZE - 1);
}

/* The mesh vertex made for this corner and texture coordinate pair, or -1. A table slot with vertex 0 is empty: the vertex number is kept plus 1. */
static int find_shared(int corner, float u, float v)
{
    uint32_t slot = share_slot(corner, u, v);

    while (shared[slot].vertex != 0) {
        if (shared[slot].corner == corner && shared[slot].u == u && shared[slot].v == v)
            return shared[slot].vertex - 1;
        slot = (slot + 1) & (SHARE_SIZE - 1);
    }
    return -1;
}

static void remember_shared(int corner, float u, float v, int vertex)
{
    uint32_t slot = share_slot(corner, u, v);

    while (shared[slot].vertex != 0)
        slot = (slot + 1) & (SHARE_SIZE - 1);
    shared[slot].corner = corner;
    shared[slot].u = u;
    shared[slot].v = v;
    shared[slot].vertex = vertex + 1;
}

static int add_part(const BlockMeshPart *part)
{
    static uint8_t buffer[MEDIA_CSM2_MAX_FILE + 1];
    const AssetRegistry *registry = asset_core_registry(ASSET_KIND_MODEL);
    char path[ASSET_PATH_SIZE];
    CsmView view;
    void *file;
    size_t got;
    int number;
    uint32_t t, c;
    int start_verts, start_tris;

    if (registry == NULL || (number = asset_registry_find_key(registry, part->model)) < 0 ||
        asset_core_registry_file(ASSET_KIND_MODEL, number, path, sizeof path) != 1)
        return 0;
    file = asset_open(path);
    if (file == NULL)
        return 0;
    got = os_fread(buffer, 1, sizeof buffer, file);
    os_fclose(file);
    memset(&view, 0, sizeof view);
    if (media_check_csm(buffer, got, &view) != NULL || view.tris == 0)
        return 0;
    if (g_tempmesh.num_tris + (int)view.tris > MESH_TRIS)
        return 0;
    memset(shared, 0, sizeof shared);
    start_verts = g_tempmesh.num_verts;
    start_tris = g_tempmesh.num_tris;
    for (t = 0; t < view.tris; t++) {
        int corner[3], tri = g_tempmesh.num_tris;
        const vec3 along_x = {1.0f, 0.0f, 0.0f};
        vec3 p[3], face;
        int ok = 1, smooth_tri;

        for (c = 0; c < 3; c++) {
            corner[c] = read_int(view.tri + (size_t)t * 12 + c * 4);
            if (corner[c] < 0 || (uint32_t)corner[c] >= view.verts)
                ok = 0;
        }
        if (!ok)
            continue;
        for (c = 0; c < 3; c++) {
            vec3 v = read_vec(view.vert + (size_t)corner[c] * 12);

            v = turn(v, part->turn);
            p[c].x = v.x * part->scale + part->pos[0];
            p[c].y = v.y * part->scale + part->pos[1];
            p[c].z = v.z * part->scale + part->pos[2];
        }
        face.x = (p[1].y - p[0].y) * (p[2].z - p[0].z) - (p[1].z - p[0].z) * (p[2].y - p[0].y);
        face.y = (p[1].z - p[0].z) * (p[2].x - p[0].x) - (p[1].x - p[0].x) * (p[2].z - p[0].z);
        face.z = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[1].y - p[0].y) * (p[2].x - p[0].x);
        {
            float length = sqrtf(face.x * face.x + face.y * face.y + face.z * face.z);

            if (length > 0.0f) {
                face.x /= length;
                face.y /= length;
                face.z /= length;
            }
        }
        /* The meaning of the per vertex vectors of a version 1 file is not settled, so such a part gets the normal of its face.
         * A version 2 file has a NORM chunk: a triangle that is not flat takes the normal of the vertex, which smooths the
         * surface. The tangent is fixed. */
        smooth_tri = view.have_normal && (!view.have_shad || read_int(view.shad + (size_t)t * 4) != MEDIA_CSM2_FLAT);
        for (c = 0; c < 3; c++) {
            float u = view.have_texc ? read_float(view.texc + (size_t)t * 24 + c * 8) : 0.0f;
            float w = view.have_texc ? read_float(view.texc + (size_t)t * 24 + c * 8 + 4) : 0.0f;
            int v = smooth_tri ? find_shared(corner[c], u, w) : -1;

            if (v < 0) {
                vec3 n = face;

                if (g_tempmesh.num_verts >= MESH_VERTS) {
                    /* The mesh is full: the part leaves nothing behind. */
                    g_tempmesh.num_verts = start_verts;
                    g_tempmesh.num_tris = start_tris;
                    return 0;
                }
                if (smooth_tri) {
                    vec3 smooth = turn(read_vec(view.normal + (size_t)corner[c] * 12), part->turn);
                    float length = sqrtf(smooth.x * smooth.x + smooth.y * smooth.y + smooth.z * smooth.z);

                    if (length > 0.0f) {
                        n.x = smooth.x / length;
                        n.y = smooth.y / length;
                        n.z = smooth.z / length;
                    }
                }
                v = g_tempmesh.num_verts++;
                g_tempmesh.verts[v] = p[c];
                g_tempmesh.tangents[v] = turn(along_x, part->turn);
                g_tempmesh.normals[v] = n;
                g_tempmesh.uvs[v].x = u;
                g_tempmesh.uvs[v].y = w;
                g_tempmesh.uvs[v].z = 0.0f;
                if (smooth_tri)
                    remember_shared(corner[c], u, w, v);
            }
            g_tempmesh.tris[tri].verts[c] = v;
        }
        g_tempmesh.tri_slots[tri] = part->slot;
        g_tempmesh.num_tris++;
    }
    return 1;
}

int block_parts_add(const BlockChunks *chunks)
{
    int i, added = 0;

    for (i = 0; i < chunks->part_count; i++)
        added += add_part(&chunks->parts[i]);
    return added;
}
