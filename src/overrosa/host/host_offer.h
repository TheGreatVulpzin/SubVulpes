/* The offer writer of a host: it turns a catalog into the JSON text of the offer. The text passes
 * offer_parse with the limits of the client. See docs/protocol.md. */
#ifndef SR_HOST_OFFER_H
#define SR_HOST_OFFER_H

#include <stddef.h>
#include <stdint.h>

#include "host_catalog.h"

/* What the host says about itself in the offer. */
typedef struct HostPlugin {
    const char *id;
    const char *name;
    const char *version;
} HostPlugin;

/* What the server says about itself in the offer: a message of the day (UTF-8, at most 256 characters) and
 * the image (the hash and the size of a PNG). Both are optional. */
/* A line of information about the server: a name and a value. */
typedef struct HostDetail {
    const char *name;
    const char *value;
} HostDetail;

typedef struct HostInfo {
    const char *motd;
    const char *icon_sha256;
    uint32_t icon_size;
    /* The lines of information (at most OFFER_MAX_DETAILS) and the names of the players (at most
     * OFFER_MAX_PLAYERS). Both are optional. */
    const HostDetail *details;
    int detail_count;
    const char *const *players;
    int player_count;
} HostInfo;

/* Write the offer for a catalog. "mods" gives the mods to offer, in order, as indexes of the
 * catalog. A client that cannot take a world mod gets "incompatible" from the policy, not from here.
 * "status" is "ok", "incompatible" or "none": "ok" needs at least one mod, the others need none, and
 * "incompatible" needs a reason. The result is a text that the caller frees with free(). Return NULL
 * when the memory fails or the text is longer than OFFER_MAX_BYTES. "length" gets the length. */
char *host_offer_write(const HostCatalog *catalog, const int *mods, int mod_count, OfferStatus status,
                       const char *reason, const HostPlugin *plugins, int plugin_count, const HostInfo *info, size_t *length);

/* Add the text of "text" to a JSON string. Quotes, backslashes and control characters are escaped. */
size_t host_json_escape(char *out, size_t size, const char *text);

#endif /* SR_HOST_OFFER_H */
