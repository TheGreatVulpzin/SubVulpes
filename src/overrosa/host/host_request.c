/* The reader of an offer request. */
#include "host_request.h"

#include <string.h>

#include "json_read.h"

#ifdef _WIN32
#define host_stricmp _stricmp
#else
#include <strings.h>
#define host_stricmp strcasecmp
#endif

enum { SEEN_API = 1, SEEN_CLIENT = 2, SEEN_LIMITS = 4, SEEN_KINDS = 8, SEEN_MAPS = 16 };

int host_kind_of_path(const char *path)
{
    const char *dot = strrchr(path, '.');

    if (dot == NULL)
        return 0;
    if (host_stricmp(dot, ".png") == 0)
        return HOST_KIND_PNG;
    if (host_stricmp(dot, ".dds") == 0)
        return HOST_KIND_DDS;
    if (host_stricmp(dot, ".wav") == 0)
        return HOST_KIND_WAV;
    if (host_stricmp(dot, ".csm") == 0)
        return HOST_KIND_CSM;
    if (host_stricmp(dot, ".sbc") == 0)
        return HOST_KIND_SBC;
    if (host_stricmp(dot, ".sbb") == 0)
        return HOST_KIND_SBB;
    if (host_stricmp(dot, ".sbl") == 0)
        return HOST_KIND_SBL;
    if (host_stricmp(dot, ".ini") == 0)
        return HOST_KIND_INI;
    return 0;
}

static int kind_of_name(const char *name)
{
    static const struct {
        const char *name;
        int kind;
    } names[] = {{"png", HOST_KIND_PNG}, {"dds", HOST_KIND_DDS}, {"wav", HOST_KIND_WAV}, {"csm", HOST_KIND_CSM},
                 {"sbc", HOST_KIND_SBC}, {"sbb", HOST_KIND_SBB}, {"sbl", HOST_KIND_SBL}, {"ini", HOST_KIND_INI}};
    size_t i;

    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strcmp(names[i].name, name) == 0)
            return names[i].kind;
    return 0;
}

/* An array of format names. A name that the host does not know is skipped: a newer client may list
 * more formats. At most 16 entries. */
static int parse_formats(JsonParser *p, int *kinds)
{
    int count = 0, first = 1;

    if (!json_expect(p, '['))
        return 0;
    for (;;) {
        char name[16];

        if (json_peek(p, ']')) {
            p->at++;
            return 1;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (++count > 16)
            return FAIL(p, OFFER_ERR_LIMIT);
        if (!json_string(p, name, sizeof name))
            return 0;
        *kinds |= kind_of_name(name);
    }
}

/* The object "kinds": texture, sound, model, map and items lists. */
static int parse_kinds(JsonParser *p, int *kinds)
{
    int first = 1, seen = 0;

    if (++p->depth > OFFER_MAX_DEPTH)
        return FAIL(p, OFFER_ERR_DEPTH);
    if (!json_expect(p, '{'))
        return 0;
    for (;;) {
        char key[32];
        int bit = 0;

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return 0;
        if (strcmp(key, "texture") == 0)
            bit = 1;
        else if (strcmp(key, "sound") == 0)
            bit = 2;
        else if (strcmp(key, "model") == 0)
            bit = 4;
        else if (strcmp(key, "map") == 0)
            bit = 8;
        else if (strcmp(key, "items") == 0)
            bit = 16;
        if (bit == 0) {
            if (!json_skip(p))
                return 0;
            continue;
        }
        if (seen & bit)
            return FAIL(p, OFFER_ERR_FIELD);
        seen |= bit;
        if (!parse_formats(p, kinds))
            return 0;
    }
    p->depth--;
    return 1;
}

static int parse_limits(JsonParser *p, HostRequest *out)
{
    int first = 1, seen = 0;

    if (++p->depth > OFFER_MAX_DEPTH)
        return FAIL(p, OFFER_ERR_DEPTH);
    if (!json_expect(p, '{'))
        return 0;
    for (;;) {
        char key[32];
        uint64_t value;
        int bit;

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return 0;
        if (strcmp(key, "file") == 0)
            bit = 1;
        else if (strcmp(key, "mod") == 0)
            bit = 2;
        else if (strcmp(key, "total") == 0)
            bit = 4;
        else if (strcmp(key, "texture_pixels") == 0)
            bit = 8;
        else if (strcmp(key, "sound_seconds") == 0)
            bit = 16;
        else {
            if (!json_skip(p))
                return 0;
            continue;
        }
        if (seen & bit)
            return FAIL(p, OFFER_ERR_FIELD);
        seen |= bit;
        if (!json_uint(p, &value, 0xffffffffffull))
            return 0;
        if (bit == 1)
            out->limits.file = value > 0xffffffffu ? 0xffffffffu : (uint32_t)value;
        else if (bit == 2)
            out->limits.mod = value > 0xffffffffu ? 0xffffffffu : (uint32_t)value;
        else if (bit == 4)
            out->limits.total = value;
        else if (bit == 8)
            out->texture_pixels = value > 0xffffffffu ? 0xffffffffu : (uint32_t)value;
        else
            out->sound_seconds = value > 0xffffffffu ? 0xffffffffu : (uint32_t)value;
    }
    p->depth--;
    return (seen & 7) == 7 ? 1 : FAIL(p, OFFER_ERR_FIELD);
}

static OfferError parse_request(JsonParser *p, HostRequest *out)
{
    int first = 1, seen = 0;

    if (!json_expect(p, '{'))
        return p->error;
    p->depth = 1;
    for (;;) {
        char key[32];
        int bit = 0;

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return p->error;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return p->error;
        if (strcmp(key, "api") == 0)
            bit = SEEN_API;
        else if (strcmp(key, "client") == 0)
            bit = SEEN_CLIENT;
        else if (strcmp(key, "limits") == 0)
            bit = SEEN_LIMITS;
        else if (strcmp(key, "kinds") == 0)
            bit = SEEN_KINDS;
        else if (strcmp(key, "maps") == 0)
            bit = SEEN_MAPS;
        if (bit == 0) {
            if (!json_skip(p))
                return p->error;
            continue;
        }
        if (seen & bit)
            return OFFER_ERR_FIELD;
        seen |= bit;
        if (bit == SEEN_API) {
            uint64_t api;

            if (!json_uint(p, &api, 255) || api < 1)
                return p->error ? p->error : OFFER_ERR_FIELD;
            out->api = (int)api;
        } else if (bit == SEEN_CLIENT) {
            if (!json_string(p, out->client, sizeof out->client))
                return p->error;
        } else if (bit == SEEN_LIMITS) {
            if (!parse_limits(p, out))
                return p->error;
        } else if (bit == SEEN_KINDS) {
            if (!parse_kinds(p, &out->kinds))
                return p->error;
        } else if (!json_bool(p, &out->maps)) {
            return p->error;
        }
    }
    json_skip_space(p);
    if (p->at != p->end)
        return OFFER_ERR_SYNTAX;
    return (seen & (SEEN_API | SEEN_LIMITS)) == (SEEN_API | SEEN_LIMITS) ? OFFER_ERR_NONE : OFFER_ERR_FIELD;
}

OfferError host_request_parse(const char *json, size_t length, HostRequest *out)
{
    JsonParser parser;
    OfferError error;

    memset(out, 0, sizeof *out);
    if (json == NULL || length == 0 || length > HOST_REQUEST_MAX_BYTES)
        return OFFER_ERR_SIZE;
    parser.at = json;
    parser.end = json + length;
    parser.depth = 0;
    parser.error = OFFER_ERR_NONE;
    error = parse_request(&parser, out);
    if (error != OFFER_ERR_NONE)
        memset(out, 0, sizeof *out);
    return error;
}
