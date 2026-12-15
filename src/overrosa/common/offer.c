/* The reader of an offer.
 *
 * The offer comes from a server, so the reader trusts nothing. It reads the JSON text once, with
 * a limit on the length, on the depth, on each count and on each text. It knows the fields of
 * docs/protocol.md and skips the others (with the same depth limit). It refuses the whole offer
 * for the first thing that breaks a rule, and then frees what it made.
 */
#include "offer.h"

#include <stdlib.h>
#include <string.h>

#include "asset_core.h"
#include "asset_slots.h"
#include "files.h"
#include "json_read.h"

#ifdef _WIN32
#define offer_stricmp _strnicmp
#else
#include <strings.h>
#define offer_stricmp strncasecmp
#endif

OfferLimits offer_default_limits(void)
{
    OfferLimits limits;

    limits.api = ASSET_API;
    limits.file = CONTENT_FILE_BYTES;
    limits.mod = CONTENT_MOD_BYTES;
    limits.total = CONTENT_TOTAL_BYTES;
    return limits;
}

/* The rules for an address of a file: HTTPS, at most 512 printable characters, no user name or
 * fragment, and a host name that is not an IP address, not localhost and not a bracket form. */
static int url_ok(const char *url)
{
    const char *host, *authority_end, *stop;
    size_t length = strlen(url), i;
    int only_numbers = 1;

    if (length == 0 || length > OFFER_MAX_URL || strncmp(url, "https://", 8) != 0)
        return 0;
    for (i = 0; i < length; i++)
        if ((unsigned char)url[i] < 0x21 || (unsigned char)url[i] > 0x7e || url[i] == '#')
            return 0;
    host = url + 8;
    /* The authority ends at the first slash or question mark. A user name is an at sign in it. */
    for (authority_end = host; *authority_end && *authority_end != '/' && *authority_end != '?'; authority_end++)
        if (*authority_end == '@' || *authority_end == '[')
            return 0;
    for (stop = host; stop < authority_end && *stop != ':'; stop++)
        if (!((*stop >= '0' && *stop <= '9') || *stop == '.'))
            only_numbers = 0;
    if (stop == host || only_numbers)
        return 0;
    if ((size_t)(stop - host) == 9 && offer_stricmp(host, "localhost", 9) == 0)
        return 0;
    if ((size_t)(stop - host) > 10 && offer_stricmp(stop - 10, ".localhost", 10) == 0)
        return 0;
    return 1;
}

int offer_url_ok(const char *url)
{
    return url_ok(url);
}

/* The hosts of GitHub for a file: a repository (and its releases), the raw files, and the two hosts that a
 * release redirects to. The client has the same list (url_default_trusted), and a test compares the two. */
static const char *const github_hosts[] = {"github.com", "raw.githubusercontent.com", "release-assets.githubusercontent.com",
                                           "objects.githubusercontent.com"};

int offer_url_github(const char *url)
{
    size_t length, i;
    const char *host;

    if (!url_ok(url))
        return 0;
    host = url + 8;
    for (length = 0; host[length] && host[length] != '/' && host[length] != '?'; length++)
        ;
    for (i = 0; i < sizeof github_hosts / sizeof github_hosts[0]; i++)
        if (strlen(github_hosts[i]) == length && offer_stricmp(host, github_hosts[i], length) == 0)
            return 1;
    return 0;
}

static int hash_ok(const char *hash)
{
    int i;

    if (strlen(hash) != 64)
        return 0;
    for (i = 0; i < 64; i++)
        if (!((hash[i] >= '0' && hash[i] <= '9') || (hash[i] >= 'a' && hash[i] <= 'f')))
            return 0;
    return 1;
}

static int parse_urls(JsonParser *p, OfferFile *file)
{
    int first = 1;

    if (!json_expect(p, '['))
        return 0;
    for (;;) {
        char text[OFFER_MAX_URL + 1];
        size_t length;

        if (json_peek(p, ']')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (file->url_count >= OFFER_MAX_URLS)
            return FAIL(p, OFFER_ERR_LIMIT);
        if (!json_string(p, text, sizeof text))
            return p->error == OFFER_ERR_FIELD ? (p->error = OFFER_ERR_URL, 0) : 0;
        if (!url_ok(text))
            return FAIL(p, OFFER_ERR_URL);
        length = strlen(text);
        file->urls[file->url_count] = malloc(length + 1);
        if (file->urls[file->url_count] == NULL)
            return FAIL(p, OFFER_ERR_MEMORY);
        memcpy(file->urls[file->url_count], text, length + 1);
        file->url_count++;
    }
    return 1;
}

enum { HAVE_PATH = 1, HAVE_HASH = 2, HAVE_SIZE = 4, HAVE_URLS = 8 };

static int parse_file(JsonParser *p, OfferFile *file, const OfferLimits *limits)
{
    unsigned have = 0;
    int first = 1;

    if (!json_expect(p, '{'))
        return 0;
    for (;;) {
        char key[64];

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return FAIL(p, OFFER_ERR_SYNTAX);
        if (strcmp(key, "path") == 0 && !(have & HAVE_PATH)) {
            have |= HAVE_PATH;
            if (!json_string(p, file->path, sizeof file->path))
                return p->error == OFFER_ERR_FIELD ? (p->error = OFFER_ERR_PATH, 0) : 0;
        } else if (strcmp(key, "sha256") == 0 && !(have & HAVE_HASH)) {
            have |= HAVE_HASH;
            if (!json_string(p, file->sha256, sizeof file->sha256))
                return p->error == OFFER_ERR_FIELD ? (p->error = OFFER_ERR_HASH, 0) : 0;
        } else if (strcmp(key, "size") == 0 && !(have & HAVE_SIZE)) {
            uint64_t size;

            have |= HAVE_SIZE;
            if (!json_uint(p, &size, limits->file))
                return 0;
            file->size = (uint32_t)size;
        } else if (strcmp(key, "urls") == 0 && !(have & HAVE_URLS)) {
            have |= HAVE_URLS;
            if (!parse_urls(p, file))
                return 0;
        } else if (strcmp(key, "path") == 0 || strcmp(key, "sha256") == 0 || strcmp(key, "size") == 0 ||
                   strcmp(key, "urls") == 0) {
            return FAIL(p, OFFER_ERR_FIELD);
        } else if (!json_skip(p)) {
            return 0;
        }
    }
    if ((have & (HAVE_PATH | HAVE_HASH | HAVE_SIZE)) != (HAVE_PATH | HAVE_HASH | HAVE_SIZE))
        return FAIL(p, OFFER_ERR_FIELD);
    if (!asset_path_is_slot(file->path))
        return FAIL(p, OFFER_ERR_PATH);
    if (!hash_ok(file->sha256))
        return FAIL(p, OFFER_ERR_HASH);
    return 1;
}

static int path_compare(const void *a, const void *b)
{
    return strcmp((*(const OfferFile *const *)a)->path, (*(const OfferFile *const *)b)->path);
}

static int parse_files(JsonParser *p, OfferMod *mod, const OfferLimits *limits)
{
    int first = 1, capacity = 0, i;
    uint64_t sum = 0;
    const OfferFile **sorted;

    if (!json_expect(p, '['))
        return 0;
    for (;;) {
        OfferFile *file;

        if (json_peek(p, ']')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (mod->file_count >= OFFER_MAX_FILES)
            return FAIL(p, OFFER_ERR_LIMIT);
        if (mod->file_count >= capacity) {
            OfferFile *grown;
            int more = capacity == 0 ? 16 : capacity * 2;

            if (more > OFFER_MAX_FILES)
                more = OFFER_MAX_FILES;
            grown = realloc(mod->files, (size_t)more * sizeof *grown);
            if (grown == NULL)
                return FAIL(p, OFFER_ERR_MEMORY);
            mod->files = grown;
            capacity = more;
        }
        file = &mod->files[mod->file_count];
        memset(file, 0, sizeof *file);
        mod->file_count++;
        if (!parse_file(p, file, limits))
            return 0;
        sum += file->size;
        if (sum > limits->mod)
            return FAIL(p, OFFER_ERR_LIMIT);
    }
    /* No path twice in a mod, and a world file needs a required mod that changes the simulation. */
    sorted = malloc((size_t)(mod->file_count > 0 ? mod->file_count : 1) * sizeof *sorted);
    if (sorted == NULL)
        return FAIL(p, OFFER_ERR_MEMORY);
    for (i = 0; i < mod->file_count; i++)
        sorted[i] = &mod->files[i];
    qsort(sorted, (size_t)mod->file_count, sizeof *sorted, path_compare);
    for (i = 1; i < mod->file_count; i++)
        if (strcmp(sorted[i - 1]->path, sorted[i]->path) == 0) {
            free(sorted);
            return FAIL(p, OFFER_ERR_DUPLICATE);
        }
    free(sorted);
    return 1;
}

enum { HAVE_ID = 1, HAVE_NAME = 2, HAVE_VERSION = 4, HAVE_REQUIRED = 8, HAVE_SIM = 16, HAVE_FILES = 32 };

static int parse_mod(JsonParser *p, OfferMod *mod, const OfferLimits *limits)
{
    unsigned have = 0;
    int first = 1, i;

    if (!json_expect(p, '{'))
        return 0;
    for (;;) {
        char key[64];

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return FAIL(p, OFFER_ERR_SYNTAX);
        if (strcmp(key, "id") == 0 && !(have & HAVE_ID)) {
            have |= HAVE_ID;
            if (!json_string(p, mod->id, sizeof mod->id))
                return 0;
        } else if (strcmp(key, "name") == 0 && !(have & HAVE_NAME)) {
            have |= HAVE_NAME;
            if (!json_string(p, mod->name, sizeof mod->name))
                return 0;
        } else if (strcmp(key, "version") == 0 && !(have & HAVE_VERSION)) {
            have |= HAVE_VERSION;
            if (!json_string(p, mod->version, sizeof mod->version))
                return 0;
        } else if (strcmp(key, "required") == 0 && !(have & HAVE_REQUIRED)) {
            have |= HAVE_REQUIRED;
            if (!json_bool(p, &mod->required))
                return 0;
        } else if (strcmp(key, "sim") == 0 && !(have & HAVE_SIM)) {
            have |= HAVE_SIM;
            if (!json_bool(p, &mod->sim))
                return 0;
        } else if (strcmp(key, "files") == 0 && !(have & HAVE_FILES)) {
            have |= HAVE_FILES;
            if (!parse_files(p, mod, limits))
                return 0;
        } else if (strcmp(key, "id") == 0 || strcmp(key, "name") == 0 || strcmp(key, "version") == 0 ||
                   strcmp(key, "required") == 0 || strcmp(key, "sim") == 0 || strcmp(key, "files") == 0) {
            return FAIL(p, OFFER_ERR_FIELD);
        } else if (!json_skip(p)) {
            return 0;
        }
    }
    if ((have & (HAVE_ID | HAVE_NAME | HAVE_VERSION | HAVE_REQUIRED | HAVE_SIM | HAVE_FILES)) !=
        (HAVE_ID | HAVE_NAME | HAVE_VERSION | HAVE_REQUIRED | HAVE_SIM | HAVE_FILES))
        return FAIL(p, OFFER_ERR_FIELD);
    if (!sr_name_ok(mod->id) || mod->name[0] == 0)
        return FAIL(p, OFFER_ERR_FIELD);
    for (i = 0; i < mod->file_count; i++)
        if (asset_path_is_world_slot(mod->files[i].path) && !(mod->required && mod->sim))
            return FAIL(p, OFFER_ERR_WORLD);
    return 1;
}

static int parse_mods(JsonParser *p, Offer *offer, const OfferLimits *limits)
{
    int first = 1, i;
    uint64_t total = 0;

    if (!json_expect(p, '['))
        return 0;
    for (;;) {
        OfferMod *mod;
        int k;

        if (json_peek(p, ']')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (offer->mod_count >= OFFER_MAX_MODS)
            return FAIL(p, OFFER_ERR_LIMIT);
        mod = &offer->mods[offer->mod_count++];
        memset(mod, 0, sizeof *mod);
        if (!parse_mod(p, mod, limits))
            return 0;
        for (k = 0; k < offer->mod_count - 1; k++)
            if (strcmp(offer->mods[k].id, mod->id) == 0)
                return FAIL(p, OFFER_ERR_DUPLICATE);
        for (i = 0; i < mod->file_count; i++)
            total += mod->files[i].size;
        if (total > limits->total)
            return FAIL(p, OFFER_ERR_LIMIT);
    }
    return 1;
}

/* The plugins are information only: keep the id, the name and the version of at most 32. */
static int parse_plugins(JsonParser *p, Offer *offer)
{
    int first = 1;

    if (!json_expect(p, '['))
        return 0;
    for (;;) {
        OfferPlugin *plugin;
        int object_first = 1;

        if (json_peek(p, ']')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (offer->plugin_count >= OFFER_MAX_PLUGINS)
            return FAIL(p, OFFER_ERR_LIMIT);
        plugin = &offer->plugins[offer->plugin_count++];
        memset(plugin, 0, sizeof *plugin);
        if (!json_expect(p, '{'))
            return 0;
        for (;;) {
            char key[64];

            if (json_peek(p, '}')) {
                p->at++;
                break;
            }
            if (!object_first && !json_expect(p, ','))
                return 0;
            object_first = 0;
            if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
                return FAIL(p, OFFER_ERR_SYNTAX);
            if (strcmp(key, "id") == 0) {
                if (!json_string(p, plugin->id, sizeof plugin->id))
                    return 0;
            } else if (strcmp(key, "name") == 0) {
                if (!json_string(p, plugin->name, sizeof plugin->name))
                    return 0;
            } else if (strcmp(key, "version") == 0) {
                if (!json_string(p, plugin->version, sizeof plugin->version))
                    return 0;
            } else if (!json_skip(p)) {
                return 0;
            }
        }
    }
    return 1;
}

enum { HAVE_API = 1, HAVE_STATUS = 2, HAVE_MODS = 4, HAVE_REASON = 8, HAVE_PLUGINS = 16, HAVE_MOTD = 32, HAVE_ICON = 64, HAVE_DETAILS = 128, HAVE_PLAYERS = 256 };

/* The image of the server: {"sha256": ..., "size": ...}. */
static int parse_icon(JsonParser *p, Offer *offer)
{
    unsigned have = 0;
    int first = 1;

    if (!json_expect(p, '{'))
        return 0;
    for (;;) {
        char key[64];

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return FAIL(p, OFFER_ERR_SYNTAX);
        if (strcmp(key, "sha256") == 0 && !(have & 1)) {
            have |= 1;
            if (!json_string(p, offer->icon_sha256, sizeof offer->icon_sha256))
                return p->error == OFFER_ERR_FIELD ? (p->error = OFFER_ERR_HASH, 0) : 0;
        } else if (strcmp(key, "size") == 0 && !(have & 2)) {
            uint64_t size;

            have |= 2;
            if (!json_uint(p, &size, OFFER_ICON_MAX))
                return 0;
            offer->icon_size = (uint32_t)size;
        } else if (strcmp(key, "sha256") == 0 || strcmp(key, "size") == 0) {
            return FAIL(p, OFFER_ERR_FIELD);
        } else if (!json_skip(p)) {
            return 0;
        }
    }
    if (have != 3 || offer->icon_size == 0)
        return FAIL(p, OFFER_ERR_FIELD);
    if (!hash_ok(offer->icon_sha256))
        return FAIL(p, OFFER_ERR_HASH);
    offer->has_icon = 1;
    return 1;
}

/* The names of the players: an array of strings. */
static int parse_players(JsonParser *p, Offer *offer)
{
    int first = 1;

    if (!json_expect(p, '['))
        return 0;
    for (;;) {
        if (json_peek(p, ']')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (offer->player_count >= OFFER_MAX_PLAYERS)
            return FAIL(p, OFFER_ERR_LIMIT);
        if (!json_string(p, offer->players[offer->player_count], OFFER_PLAYER_NAME))
            return 0;
        offer->player_count++;
    }
    return 1;
}

/* One line of information: {"name": ..., "value": ...}. */
static int parse_detail(JsonParser *p, OfferDetail *detail)
{
    unsigned have = 0;
    int first = 1;

    if (!json_expect(p, '{'))
        return 0;
    for (;;) {
        char key[32];

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return FAIL(p, OFFER_ERR_SYNTAX);
        if (strcmp(key, "name") == 0 && !(have & 1)) {
            have |= 1;
            if (!json_string(p, detail->name, sizeof detail->name))
                return 0;
        } else if (strcmp(key, "value") == 0 && !(have & 2)) {
            have |= 2;
            if (!json_string(p, detail->value, sizeof detail->value))
                return 0;
        } else if (strcmp(key, "name") == 0 || strcmp(key, "value") == 0) {
            return FAIL(p, OFFER_ERR_FIELD);
        } else if (!json_skip(p)) {
            return 0;
        }
    }
    if (have != 3 || detail->name[0] == 0)
        return FAIL(p, OFFER_ERR_FIELD);
    return 1;
}

static int parse_details(JsonParser *p, Offer *offer)
{
    int first = 1;

    if (!json_expect(p, '['))
        return 0;
    for (;;) {
        if (json_peek(p, ']')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (offer->detail_count >= OFFER_MAX_DETAILS)
            return FAIL(p, OFFER_ERR_LIMIT);
        if (!parse_detail(p, &offer->details[offer->detail_count]))
            return 0;
        offer->detail_count++;
    }
    return 1;
}

static OfferError parse_offer(JsonParser *p, const OfferLimits *limits, Offer *offer)
{
    unsigned have = 0;
    int first = 1;
    char status[16] = "";

    if (!json_expect(p, '{'))
        return p->error;
    for (;;) {
        char key[64];

        if (json_peek(p, '}')) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return p->error;
        first = 0;
        if (!json_string(p, key, sizeof key) || !json_expect(p, ':'))
            return p->error ? p->error : OFFER_ERR_SYNTAX;
        if (strcmp(key, "api") == 0 && !(have & HAVE_API)) {
            uint64_t api;

            have |= HAVE_API;
            if (!json_uint(p, &api, 1000))
                return p->error;
            offer->api = (int)api;
        } else if (strcmp(key, "status") == 0 && !(have & HAVE_STATUS)) {
            have |= HAVE_STATUS;
            if (!json_string(p, status, sizeof status))
                return p->error;
        } else if (strcmp(key, "reason") == 0 && !(have & HAVE_REASON)) {
            have |= HAVE_REASON;
            if (!json_string(p, offer->reason, sizeof offer->reason))
                return p->error;
        } else if (strcmp(key, "mods") == 0 && !(have & HAVE_MODS)) {
            have |= HAVE_MODS;
            if (!parse_mods(p, offer, limits))
                return p->error;
        } else if (strcmp(key, "plugins") == 0 && !(have & HAVE_PLUGINS)) {
            have |= HAVE_PLUGINS;
            if (!parse_plugins(p, offer))
                return p->error;
        } else if (strcmp(key, "motd") == 0 && !(have & HAVE_MOTD)) {
            have |= HAVE_MOTD;
            if (!json_string(p, offer->motd, sizeof offer->motd))
                return p->error;
        } else if (strcmp(key, "icon") == 0 && !(have & HAVE_ICON)) {
            have |= HAVE_ICON;
            if (!parse_icon(p, offer))
                return p->error;
        } else if (strcmp(key, "details") == 0 && !(have & HAVE_DETAILS)) {
            have |= HAVE_DETAILS;
            if (!parse_details(p, offer))
                return p->error;
        } else if (strcmp(key, "players") == 0 && !(have & HAVE_PLAYERS)) {
            have |= HAVE_PLAYERS;
            if (!parse_players(p, offer))
                return p->error;
        } else if (strcmp(key, "api") == 0 || strcmp(key, "status") == 0 || strcmp(key, "reason") == 0 ||
                   strcmp(key, "mods") == 0 || strcmp(key, "plugins") == 0 || strcmp(key, "motd") == 0 ||
                   strcmp(key, "icon") == 0 || strcmp(key, "details") == 0 || strcmp(key, "players") == 0) {
            return OFFER_ERR_FIELD;
        } else if (!json_skip(p)) {
            return p->error;
        }
    }
    json_skip_space(p);
    if (p->at != p->end)
        return OFFER_ERR_SYNTAX;
    if (!(have & HAVE_API) || !(have & HAVE_STATUS))
        return OFFER_ERR_FIELD;
    if (offer->api < 1 || offer->api > limits->api)
        return OFFER_ERR_API;
    if (strcmp(status, "ok") == 0)
        offer->status = OFFER_STATUS_OK;
    else if (strcmp(status, "incompatible") == 0)
        offer->status = OFFER_STATUS_INCOMPATIBLE;
    else if (strcmp(status, "none") == 0)
        offer->status = OFFER_STATUS_NONE;
    else
        return OFFER_ERR_STATUS;
    if (offer->status == OFFER_STATUS_OK && offer->mod_count == 0)
        return OFFER_ERR_STATUS;
    if (offer->status != OFFER_STATUS_OK && offer->mod_count != 0)
        return OFFER_ERR_STATUS;
    if (offer->status == OFFER_STATUS_INCOMPATIBLE && offer->reason[0] == 0)
        return OFFER_ERR_STATUS;
    return OFFER_ERR_NONE;
}

void offer_free(Offer *offer)
{
    int m, f, u;

    if (offer == NULL)
        return;
    for (m = 0; m < offer->mod_count; m++) {
        for (f = 0; f < offer->mods[m].file_count; f++)
            for (u = 0; u < offer->mods[m].files[f].url_count; u++)
                free(offer->mods[m].files[f].urls[u]);
        free(offer->mods[m].files);
    }
    memset(offer, 0, sizeof *offer);
}

OfferError offer_parse(const char *json, size_t length, const OfferLimits *limits, Offer *out)
{
    JsonParser parser;
    OfferError error;

    if (out == NULL || limits == NULL)
        return OFFER_ERR_FIELD;
    memset(out, 0, sizeof *out);
    if (json == NULL || length == 0 || length > OFFER_MAX_BYTES)
        return OFFER_ERR_SIZE;
    parser.at = json;
    parser.end = json + length;
    parser.depth = 0;
    parser.error = OFFER_ERR_NONE;
    error = parse_offer(&parser, limits, out);
    if (error == OFFER_ERR_NONE && parser.error != OFFER_ERR_NONE)
        error = parser.error;
    if (error != OFFER_ERR_NONE)
        offer_free(out);
    return error;
}

const char *offer_error_text(OfferError error)
{
    static const char *const texts[OFFER_ERR_COUNT] = {
        "no error", "the offer has a bad length", "the offer is not valid JSON", "the offer nests too deep",
        "a field is missing, repeated, wrong or too long", "a version that the client does not know",
        "a status that does not fit the offer", "a limit is passed", "a path names no slot",
        "a hash is not 64 lower case hex digits", "an address breaks the rules", "a path or an id twice",
        "a world file in a mod that is not required and sim", "out of memory"};

    return error >= 0 && error < OFFER_ERR_COUNT ? texts[error] : "unknown error";
}
