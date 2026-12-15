/* The rules for the files of a mod that the client loads: models (.csm), sounds (.wav) and pictures (.png and .dds).
 * The client uses the rules for models and sounds when it loads a file, and the host and the pack tool use the same
 * code on the bytes of a file, so a file that the host offers is a file that the client accepts. The code works on
 * memory only and needs no game file. Each check returns NULL when the file is good, or a short text that
 * says what is wrong. */
#ifndef SR_MEDIA_CHECK_H
#define SR_MEDIA_CHECK_H

#include <stddef.h>

#include "content_limits.h"
#include <stdint.h>

/* Pictures: the shared image of the client holds 4096 by 4096 points. */
#define MEDIA_PNG_MAX_SIDE 4096u

/* Compressed pictures (.dds): the header of 128 bytes and the blocks of S3TC. Only DXT1 (opaque or one bit of alpha) and DXT5 (full alpha),
 * no cube map, no volume, no extra header. The side of the picture is a power of two, from 1 to MEDIA_PNG_MAX_SIDE, as the game demands for a material. A picture can have a chain
 * of levels, each half the one before it (at least 1), down to the level of 1 by 1 or fewer. */
#define MEDIA_DDS_HEADER_SIZE 128u
#define MEDIA_DDS_MAX_LEVELS 13u
/* The largest good file: 4096 by 4096 in DXT5 with all 13 levels. */
#define MEDIA_DDS_MAX_FILE (23u * 1024u * 1024u)
#define MEDIA_DDS_DXT1 1
#define MEDIA_DDS_DXT5 5

/* What a good DDS file holds. The pointers go into the bytes that were checked. */
typedef struct DdsView {
    uint32_t width, height;
    unsigned levels;
    int format; /* MEDIA_DDS_DXT1 or MEDIA_DDS_DXT5 */
    const uint8_t *level[MEDIA_DDS_MAX_LEVELS];
    size_t level_size[MEDIA_DDS_MAX_LEVELS];
} DdsView;

/* The size in bytes of one level: 4 by 4 blocks of 8 bytes (DXT1) or 16 bytes (DXT5). */
size_t media_dds_level_size(uint32_t width, uint32_t height, int format);

/* Check a whole DDS file: the signature, the header sizes and flags, the format, the sides, the number of levels, and that the bytes after
 * the header are exactly the blocks of all the levels. Fill "view" when it is not NULL. */
const char *media_check_dds(const uint8_t *file, size_t size, DdsView *view);

/* Sounds: mono, 8 or 16 bit integer samples, from 4000 to 96000 Hz, up to 30 seconds. */
#define MEDIA_WAV_MIN_RATE 4000
#define MEDIA_WAV_MAX_RATE 96000
#define MEDIA_WAV_MAX_SECONDS 30

/* Models: the model in work has room for 8192 vertices and 8192 triangles (content_limits.h). */
#define MEDIA_CSM_MAX_VERTS ((unsigned)CONTENT_MODEL_MAX_VERTS)
#define MEDIA_CSM_MAX_TRIS ((unsigned)CONTENT_MODEL_MAX_TRIS)
#define MEDIA_CSM1_HEADER_SIZE 20u
#define MEDIA_CSM2_HEADER_SIZE 8u
#define MEDIA_CSM_VEC_SIZE 12u
/* The largest file of version 2. */
#define MEDIA_CSM2_MAX_FILE (1024u * 1024u)
/* The shading numbers of version 2. */
#define MEDIA_CSM2_FLAT (-2)
#define MEDIA_CSM2_SMOOTH (-1)

/* What a good model file holds. The pointers go into the bytes that were checked, and they are valid while those
 * bytes are. Version 1 has "vert", "normal", "tangent" (verts * 12 bytes each) and "tri" (tris * 12 bytes). Version 2
 * has "vert" and "tri" always, and the other chunks when the "have" flag is set. */
typedef struct CsmView {
    int version;
    uint32_t verts, tris;
    const uint8_t *vert, *normal, *tangent, *tri;
    const uint8_t *texc, *shad;
    size_t vert_size, tri_size, texc_size, shad_size, normal_size;
    int have_texc, have_shad, have_normal;
    /* Version 2: 1 when one shading number is not flat. */
    int smooth;
} CsmView;

/* Check a whole model file, version 1 or 2. Fill "view" when it is not NULL. */
const char *media_check_csm(const uint8_t *file, size_t size, CsmView *view);

/* The rule for a sound after its header is read: the bytes of a sample (1 or 2), the channels, the rate and the
 * length of the data in bytes. Return 1 when the client takes it. */
int media_wav_rules_ok(int frequency, unsigned bytes_per_sample, unsigned channels, unsigned length);

/* Check a whole WAV file: RIFF and WAVE, the chunk fmt (integer samples) and the chunk data, then the rule above. */
const char *media_check_wav(const uint8_t *file, size_t size);

/* Check the structure of a PNG file: the signature, the header and its limits, every chunk with its checksum, the
 * palette for an indexed picture, at least one data chunk, the end chunk last. It does not decode the pixels: the
 * decoder of the client does that, with its own limits. */
const char *media_check_png(const uint8_t *file, size_t size);

#endif /* SR_MEDIA_CHECK_H */
