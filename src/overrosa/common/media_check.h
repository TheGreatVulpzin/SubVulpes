/* The rules for the files of a mod that the client loads: models (.csm), sounds (.wav) and pictures (.png).
 * The client uses the rules for models and sounds when it loads a file, and the host and the pack tool use the same
 * code on the bytes of a file, so a file that the host offers is a file that the client accepts. The code works on
 * memory only and needs no game file. Each check returns NULL when the file is good, or a short text that
 * says what is wrong. */
#ifndef SR_MEDIA_CHECK_H
#define SR_MEDIA_CHECK_H

#include <stddef.h>
#include <stdint.h>

/* Pictures: the shared image of the client holds 4096 by 4096 points. */
#define MEDIA_PNG_MAX_SIDE 4096u

/* Sounds: mono, 8 or 16 bit integer samples, from 4000 to 96000 Hz, up to 30 seconds. */
#define MEDIA_WAV_MIN_RATE 4000
#define MEDIA_WAV_MAX_RATE 96000
#define MEDIA_WAV_MAX_SECONDS 30

/* Models: the arrays of the model in work have 8192 entries each. */
#define MEDIA_CSM_MAX_VERTS 8192u
#define MEDIA_CSM_MAX_TRIS 8192u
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
