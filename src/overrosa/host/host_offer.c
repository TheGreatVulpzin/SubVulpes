/* The offer writer of a host. */
#include "host_offer.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- a text buffer that grows up to the size of an offer ---- */

typedef struct Buffer {
    char *data;
    size_t length;
    size_t capacity;
    int failed;
} Buffer;

static void put(Buffer *buffer, const char *format, ...)
{
    va_list args;
    int need;

    if (buffer->failed)
        return;
    va_start(args, format);
    need = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (need < 0 || buffer->length + (size_t)need > OFFER_MAX_BYTES) {
        buffer->failed = 1;
        return;
    }
    if (buffer->length + (size_t)need + 1 > buffer->capacity) {
        size_t capacity = buffer->capacity == 0 ? 4096 : buffer->capacity * 2;
        char *grown;

        while (capacity < buffer->length + (size_t)need + 1)
            capacity *= 2;
        grown = realloc(buffer->data, capacity);
        if (grown == NULL) {
            buffer->failed = 1;
            return;
        }
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    va_start(args, format);
    vsnprintf(buffer->data + buffer->length, buffer->capacity - buffer->length, format, args);
    va_end(args);
    buffer->length += (size_t)need;
}

size_t host_json_escape(char *out, size_t size, const char *text)
{
    static const char digits[] = "0123456789abcdef";
    size_t used = 0;

    for (; *text != 0; text++) {
        unsigned char c = (unsigned char)*text;
        char piece[8];
        size_t length;

        if (c == '"' || c == '\\') {
            piece[0] = '\\';
            piece[1] = (char)c;
            length = 2;
        } else if (c < 0x20 || c == 0x7f) {
            piece[0] = '\\';
            piece[1] = 'u';
            piece[2] = '0';
            piece[3] = '0';
            piece[4] = digits[c >> 4];
            piece[5] = digits[c & 15];
            length = 6;
        } else {
            piece[0] = (char)c;
            length = 1;
        }
        if (used + length + 1 > size)
            break;
        memcpy(out + used, piece, length);
        used += length;
    }
    if (size > 0)
        out[used] = 0;
    return used;
}

/* Put a quoted, escaped string. */
static void put_string(Buffer *buffer, const char *text)
{
    char escaped[OFFER_PATH_SIZE * 6 + 8];

    host_json_escape(escaped, sizeof escaped, text);
    put(buffer, "\"%s\"", escaped);
}

static void put_mod(Buffer *buffer, const HostMod *mod)
{
    int i;

    put(buffer, "{\"id\":");
    put_string(buffer, mod->id);
    put(buffer, ",\"name\":");
    put_string(buffer, mod->name);
    put(buffer, ",\"version\":");
    put_string(buffer, mod->version);
    put(buffer, ",\"required\":%s,\"sim\":%s,\"files\":[", mod->required ? "true" : "false", mod->sim ? "true" : "false");
    for (i = 0; i < mod->file_count; i++) {
        put(buffer, "%s{\"path\":", i > 0 ? "," : "");
        put_string(buffer, mod->files[i].path);
        put(buffer, ",\"sha256\":\"%s\",\"size\":%u", mod->files[i].sha256, (unsigned)mod->files[i].size);
        if (mod->files[i].url_count > 0) {
            int u;

            put(buffer, ",\"urls\":[");
            for (u = 0; u < mod->files[i].url_count; u++) {
                if (u > 0)
                    put(buffer, ",");
                put_string(buffer, mod->files[i].urls[u]);
            }
            put(buffer, "]");
        }
        put(buffer, "}");
    }
    put(buffer, "]}");
}

char *host_offer_write(const HostCatalog *catalog, const int *mods, int mod_count, OfferStatus status,
                       const char *reason, const HostPlugin *plugins, int plugin_count, const HostInfo *info, size_t *length)
{
    static const char *const status_text[] = {"ok", "incompatible", "none"};
    Buffer buffer = {0};
    int i, api;

    if (status == OFFER_STATUS_OK ? mod_count < 1 : mod_count != 0)
        return NULL;
    if (status == OFFER_STATUS_INCOMPATIBLE && (reason == NULL || reason[0] == 0))
        return NULL;
    if (mod_count > OFFER_MAX_MODS || plugin_count > OFFER_MAX_PLUGINS)
        return NULL;
    /* The API of the offer is the highest that a mod of it needs: a client that knows less refuses the offer. */
    api = 1;
    for (i = 0; i < mod_count; i++)
        if (mods[i] >= 0 && mods[i] < catalog->mod_count && catalog->mods[mods[i]].min_api > api)
            api = catalog->mods[mods[i]].min_api;
    put(&buffer, "{\"api\":%d,\"status\":\"%s\"", api, status_text[status]);
    if (status == OFFER_STATUS_INCOMPATIBLE) {
        put(&buffer, ",\"reason\":");
        put_string(&buffer, reason);
    }
    if (plugin_count > 0) {
        put(&buffer, ",\"plugins\":[");
        for (i = 0; i < plugin_count; i++) {
            put(&buffer, "%s{\"id\":", i > 0 ? "," : "");
            put_string(&buffer, plugins[i].id);
            put(&buffer, ",\"name\":");
            put_string(&buffer, plugins[i].name);
            put(&buffer, ",\"version\":");
            put_string(&buffer, plugins[i].version);
            put(&buffer, "}");
        }
        put(&buffer, "]");
    }
    if (info != NULL && info->motd != NULL && info->motd[0] != 0) {
        put(&buffer, ",\"motd\":");
        put_string(&buffer, info->motd);
    }
    if (info != NULL && info->icon_sha256 != NULL && info->icon_sha256[0] != 0 && info->icon_size > 0)
        put(&buffer, ",\"icon\":{\"sha256\":\"%s\",\"size\":%u}", info->icon_sha256, (unsigned)info->icon_size);
    if (info != NULL && info->detail_count > 0 && info->details != NULL) {
        put(&buffer, ",\"details\":[");
        for (i = 0; i < info->detail_count; i++) {
            put(&buffer, "%s{\"name\":", i > 0 ? "," : "");
            put_string(&buffer, info->details[i].name);
            put(&buffer, ",\"value\":");
            put_string(&buffer, info->details[i].value);
            put(&buffer, "}");
        }
        put(&buffer, "]");
    }
    if (info != NULL && info->player_count > 0 && info->players != NULL) {
        put(&buffer, ",\"players\":[");
        for (i = 0; i < info->player_count; i++) {
            put(&buffer, "%s", i > 0 ? "," : "");
            put_string(&buffer, info->players[i]);
        }
        put(&buffer, "]");
    }
    put(&buffer, ",\"mods\":[");
    for (i = 0; i < mod_count; i++) {
        if (mods[i] < 0 || mods[i] >= catalog->mod_count) {
            buffer.failed = 1;
            break;
        }
        if (i > 0)
            put(&buffer, ",");
        put_mod(&buffer, &catalog->mods[mods[i]]);
    }
    put(&buffer, "]}");
    if (buffer.failed) {
        free(buffer.data);
        return NULL;
    }
    *length = buffer.length;
    return buffer.data;
}
