#include "media_check.h"

#include <string.h>

static uint32_t word_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static uint32_t word_be(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 | (uint32_t)bytes[3];
}

/* ---- models ---- */

/* True when "count" floats from "bytes" are all finite (not infinity and not a not-a-number). */
static int floats_finite(const uint8_t *bytes, size_t count)
{
    size_t i;

    for (i = 0; i < count; i++)
        if ((word_le(bytes + i * 4) & 0x7f800000u) == 0x7f800000u)
            return 0;
    return 1;
}

/* True when every number of a list is a vertex number. */
static int indices_ok(const uint8_t *bytes, size_t count, uint32_t vertices)
{
    size_t i;

    for (i = 0; i < count; i++)
        if (word_le(bytes + i * 4) >= vertices)
            return 0;
    return 1;
}

#define TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

enum { TAG_VERT = TAG('V', 'E', 'R', 'T'), TAG_TRIS = TAG('T', 'R', 'I', 'S'), TAG_TEXC = TAG('T', 'E', 'X', 'C'),
       TAG_SHAD = TAG('S', 'H', 'A', 'D'), TAG_NORM = TAG('N', 'O', 'R', 'M') };
enum { HAVE_VERT = 1, HAVE_TRIS = 2, HAVE_TEXC = 4, HAVE_SHAD = 8, HAVE_NORM = 16 };

static const char *check_csm1(const uint8_t *file, size_t size, CsmView *view)
{
    uint32_t verts, tris;
    size_t expected;
    const uint8_t *at;

    if (size < MEDIA_CSM1_HEADER_SIZE)
        return "the model file is too short";
    verts = word_le(file + 8);
    tris = word_le(file + 16);
    if (verts == 0 || verts > MEDIA_CSM_MAX_VERTS || tris == 0 || tris > MEDIA_CSM_MAX_TRIS)
        return "the model has no vertex or no triangle, or more than 8192 of them";
    expected = MEDIA_CSM1_HEADER_SIZE + (size_t)3 * MEDIA_CSM_VEC_SIZE * ((size_t)verts + tris);
    if (size != expected)
        return "the size of the model file does not fit its counts";
    at = file + MEDIA_CSM1_HEADER_SIZE;
    if (!floats_finite(at, (size_t)verts * 9))
        return "a number of the model is not finite";
    if (!indices_ok(at + (size_t)verts * 3 * MEDIA_CSM_VEC_SIZE, (size_t)tris * 3, verts))
        return "a triangle uses a vertex that does not exist";
    if (view != NULL) {
        memset(view, 0, sizeof *view);
        view->version = 1;
        view->verts = verts;
        view->tris = tris;
        view->vert = at;
        view->normal = at + (size_t)verts * MEDIA_CSM_VEC_SIZE;
        view->tangent = at + (size_t)verts * 2 * MEDIA_CSM_VEC_SIZE;
        view->tri = at + (size_t)verts * 3 * MEDIA_CSM_VEC_SIZE;
        view->vert_size = (size_t)verts * MEDIA_CSM_VEC_SIZE;
        view->tri_size = (size_t)tris * MEDIA_CSM_VEC_SIZE;
    }
    return NULL;
}

static const char *check_csm2(const uint8_t *file, size_t size, CsmView *view)
{
    const uint8_t *vert = NULL, *tris = NULL, *texc = NULL, *shad = NULL, *norm = NULL;
    size_t vert_size = 0, tris_size = 0, texc_size = 0, shad_size = 0, norm_size = 0;
    unsigned have = 0;
    size_t at = MEDIA_CSM2_HEADER_SIZE, i;
    uint32_t verts, count, t;
    int smooth = 0;

    if (size > MEDIA_CSM2_MAX_FILE)
        return "the model file is above 1 MB";
    while (at < size) {
        uint32_t tag, length;
        unsigned bit = 0;
        const uint8_t **data = NULL;
        size_t *data_size = NULL;

        if (size - at < 8)
            return "a chunk of the model is cut";
        tag = word_le(file + at);
        length = word_le(file + at + 4);
        at += 8;
        if (length > size - at)
            return "a chunk of the model is longer than the file";
        if (tag == TAG_VERT) { bit = HAVE_VERT; data = &vert; data_size = &vert_size; }
        else if (tag == TAG_TRIS) { bit = HAVE_TRIS; data = &tris; data_size = &tris_size; }
        else if (tag == TAG_TEXC) { bit = HAVE_TEXC; data = &texc; data_size = &texc_size; }
        else if (tag == TAG_SHAD) { bit = HAVE_SHAD; data = &shad; data_size = &shad_size; }
        else if (tag == TAG_NORM) { bit = HAVE_NORM; data = &norm; data_size = &norm_size; }
        if (bit != 0) {
            if (have & bit)
                return "the model has the same chunk twice";
            have |= bit;
            *data = file + at;
            *data_size = length;
        }
        at += length;
    }
    if ((have & (HAVE_VERT | HAVE_TRIS)) != (HAVE_VERT | HAVE_TRIS))
        return "the model has no VERT chunk or no TRIS chunk";
    if (vert_size == 0 || vert_size % 12 != 0 || tris_size == 0 || tris_size % 12 != 0)
        return "the VERT or TRIS chunk has a wrong size";
    verts = (uint32_t)(vert_size / 12);
    count = (uint32_t)(tris_size / 12);
    if (verts > MEDIA_CSM_MAX_VERTS || count > MEDIA_CSM_MAX_TRIS)
        return "the model has more than 8192 vertices or triangles";
    if (!floats_finite(vert, (size_t)verts * 3))
        return "a number of the model is not finite";
    for (i = 0; i < (size_t)count * 3; i++)
        if (word_le(tris + i * 4) >= verts)
            return "a triangle uses a vertex that does not exist";
    if (have & HAVE_TEXC) {
        if (texc_size != (size_t)count * 24 || !floats_finite(texc, (size_t)count * 6))
            return "the TEXC chunk has a wrong size or a number that is not finite";
    }
    if (have & HAVE_SHAD) {
        if (shad_size != (size_t)count * 4)
            return "the SHAD chunk has a wrong size";
        for (t = 0; t < count; t++) {
            int32_t shading = (int32_t)word_le(shad + (size_t)t * 4);

            if (shading < MEDIA_CSM2_FLAT || shading > 2)
                return "a shading number of the model is out of range";
            if (shading != MEDIA_CSM2_FLAT)
                smooth = 1;
        }
    }
    if (have & HAVE_NORM) {
        if (norm_size != (size_t)verts * 12 || !floats_finite(norm, (size_t)verts * 3))
            return "the NORM chunk has a wrong size or a number that is not finite";
    }
    if (view != NULL) {
        memset(view, 0, sizeof *view);
        view->version = 2;
        view->verts = verts;
        view->tris = count;
        view->vert = vert;
        view->tri = tris;
        view->vert_size = vert_size;
        view->tri_size = tris_size;
        view->texc = texc;
        view->texc_size = texc_size;
        view->have_texc = (have & HAVE_TEXC) != 0;
        view->shad = shad;
        view->shad_size = shad_size;
        view->have_shad = (have & HAVE_SHAD) != 0;
        view->normal = norm;
        view->normal_size = norm_size;
        view->have_normal = (have & HAVE_NORM) != 0;
        view->smooth = smooth;
    }
    return NULL;
}

const char *media_check_csm(const uint8_t *file, size_t size, CsmView *view)
{
    if (file == NULL || size < 8 || memcmp(file, "CSMo", 4) != 0)
        return "the file is not a model (CSMo)";
    if (word_le(file + 4) == 1)
        return check_csm1(file, size, view);
    if (word_le(file + 4) == 2)
        return check_csm2(file, size, view);
    return "the version of the model file is not 1 or 2";
}

/* ---- sounds ---- */

int media_wav_rules_ok(int frequency, unsigned bytes_per_sample, unsigned channels, unsigned length)
{
    unsigned long long limit;

    if (channels != 1 || (bytes_per_sample != 1 && bytes_per_sample != 2))
        return 0;
    if (frequency < MEDIA_WAV_MIN_RATE || frequency > MEDIA_WAV_MAX_RATE)
        return 0;
    limit = (unsigned long long)frequency * bytes_per_sample * MEDIA_WAV_MAX_SECONDS;
    return length >= bytes_per_sample && length <= limit;
}

const char *media_check_wav(const uint8_t *file, size_t size)
{
    size_t at = 12;
    int have_format = 0, have_data = 0;
    unsigned channels = 0, bits = 0, data_length = 0;
    int rate = 0;

    if (file == NULL || size < 12 || memcmp(file, "RIFF", 4) != 0 || memcmp(file + 8, "WAVE", 4) != 0)
        return "the file is not a WAV sound (RIFF and WAVE)";
    while (at + 8 <= size) {
        uint32_t length = word_le(file + at + 4);
        const uint8_t *body = file + at + 8;
        size_t room = size - (at + 8);

        if (memcmp(file + at, "fmt ", 4) == 0) {
            if (length < 16 || length > room)
                return "the fmt chunk of the sound is cut";
            if (word_le(body) % 65536u != 1)
                return "the sound has samples that are not integers (PCM)";
            channels = (unsigned)(body[2] | body[3] << 8);
            rate = (int)word_le(body + 4);
            bits = (unsigned)(body[14] | body[15] << 8);
            have_format = 1;
        } else if (memcmp(file + at, "data", 4) == 0) {
            if (length > room)
                return "the data chunk of the sound is cut";
            data_length = length;
            have_data = 1;
            break;
        }
        if (length > room)
            return "a chunk of the sound is longer than the file";
        at += 8 + (size_t)length + (length & 1u);
    }
    if (!have_format || !have_data)
        return "the sound has no fmt chunk or no data chunk";
    if (bits != 8 && bits != 16)
        return "the sound has samples that are not 8 or 16 bit";
    if (!media_wav_rules_ok(rate, bits / 8, channels, data_length))
        return "the sound is not mono, or has a rate outside 4000 to 96000 Hz, or is empty or longer than 30 seconds";
    return NULL;
}

/* ---- pictures ---- */

static uint32_t crc_table[256];

static void crc_init(void)
{
    uint32_t n, k;

    if (crc_table[1] != 0)
        return;
    for (n = 0; n < 256; n++) {
        uint32_t c = n;

        for (k = 0; k < 8; k++)
            c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
}

static uint32_t crc_of(const uint8_t *bytes, size_t count)
{
    uint32_t c = 0xffffffffu;
    size_t i;

    for (i = 0; i < count; i++)
        c = crc_table[(c ^ bytes[i]) & 0xffu] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

/* The decoder of the client takes 8 bit samples and the color types 0, 2, 3, 4 and 6. */
static int png_depth_ok(unsigned color, unsigned depth)
{
    return depth == 8 && (color == 0 || color == 2 || color == 3 || color == 4 || color == 6);
}

const char *media_check_png(const uint8_t *file, size_t size)
{
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    size_t at = 8;
    int first = 1, have_palette = 0, have_data = 0, ended = 0;
    unsigned color = 0;

    if (file == NULL || size < 8 + 12 + 13 || memcmp(file, signature, 8) != 0)
        return "the file is not a PNG picture";
    crc_init();
    while (at < size) {
        uint32_t length;
        const uint8_t *chunk;

        if (ended)
            return "the PNG has bytes after its end chunk";
        if (size - at < 12)
            return "a chunk of the PNG is cut";
        length = word_be(file + at);
        if (length > 0x7fffffffu || (size_t)length > size - at - 12)
            return "a chunk of the PNG is longer than the file";
        chunk = file + at + 4;
        if (word_be(chunk + 4 + length) != crc_of(chunk, 4 + (size_t)length))
            return "a chunk of the PNG has a wrong checksum";
        if (first) {
            uint32_t width, height;

            if (memcmp(chunk, "IHDR", 4) != 0 || length != 13)
                return "the PNG does not start with its header";
            width = word_be(chunk + 4);
            height = word_be(chunk + 8);
            color = chunk[13];
            if (width == 0 || height == 0 || width > MEDIA_PNG_MAX_SIDE || height > MEDIA_PNG_MAX_SIDE)
                return "the picture is empty or above 4096 by 4096";
            if (!png_depth_ok(color, chunk[12]) || chunk[14] != 0 || chunk[15] != 0 || chunk[16] > 1)
                return "the PNG is not 8 bit, or has a color type or a method that the client does not read";
            first = 0;
        } else if (memcmp(chunk, "IHDR", 4) == 0) {
            return "the PNG has two headers";
        } else if (memcmp(chunk, "PLTE", 4) == 0) {
            if (have_data || have_palette || length == 0 || length % 3 != 0 || length > 768)
                return "the palette of the PNG is wrong";
            have_palette = 1;
        } else if (memcmp(chunk, "IDAT", 4) == 0) {
            have_data = 1;
        } else if (memcmp(chunk, "IEND", 4) == 0) {
            if (length != 0)
                return "the end chunk of the PNG is not empty";
            ended = 1;
        } else if ((chunk[0] & 0x20u) == 0) {
            /* A critical chunk that the decoder does not know. */
            return "the PNG has a critical chunk that the client does not know";
        }
        at += 12 + (size_t)length;
    }
    if (!ended)
        return "the PNG has no end chunk";
    if (!have_data)
        return "the PNG has no picture data";
    if (color == 3 && !have_palette)
        return "an indexed PNG has no palette";
    return NULL;
}
