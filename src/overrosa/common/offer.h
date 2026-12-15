/* The offer of a host: the list of the mods that a server has for a client. See offer.c and
 * docs/protocol.md. The reader refuses any offer that breaks a rule or a limit, and then the
 * client or the host has the offer as plain C data. */
#ifndef SR_OFFER_H
#define SR_OFFER_H

#include <stddef.h>
#include <stdint.h>

#include "content_limits.h"

#define OFFER_MAX_BYTES CONTENT_OFFER_MAX_BYTES
#define OFFER_MAX_MODS CONTENT_MAX_MODS
#define OFFER_MAX_FILES CONTENT_MOD_FILES
#define OFFER_MAX_PLUGINS 32
#define OFFER_MAX_URLS 4
#define OFFER_MAX_URL 512
#define OFFER_MAX_DEPTH 8
#define OFFER_PATH_SIZE 192
#define OFFER_MOTD_SIZE 257
#define OFFER_ICON_MAX (256 * 1024)
#define OFFER_MAX_DETAILS 8
#define OFFER_DETAIL_NAME 25
#define OFFER_DETAIL_VALUE 49
#define OFFER_MAX_PLAYERS 32
#define OFFER_PLAYER_NAME 33

typedef enum OfferStatus { OFFER_STATUS_OK, OFFER_STATUS_INCOMPATIBLE, OFFER_STATUS_NONE } OfferStatus;

typedef enum OfferError {
    OFFER_ERR_NONE,
    OFFER_ERR_SIZE,      /* the text is too long or empty */
    OFFER_ERR_SYNTAX,    /* not the JSON that the offer uses */
    OFFER_ERR_DEPTH,     /* nested deeper than the limit */
    OFFER_ERR_FIELD,     /* a missing, repeated, wrong or too long field */
    OFFER_ERR_API,       /* a version that the client does not know */
    OFFER_ERR_STATUS,    /* a status that does not fit the rest of the offer */
    OFFER_ERR_LIMIT,     /* a file, a mod or the offer above a limit, or too many entries */
    OFFER_ERR_PATH,      /* a path that names no slot */
    OFFER_ERR_HASH,      /* a hash that is not 64 lower case hex digits */
    OFFER_ERR_URL,       /* an address that the rules refuse */
    OFFER_ERR_DUPLICATE, /* the same path or the same id twice */
    OFFER_ERR_WORLD,     /* a world file in a mod that is not required and sim */
    OFFER_ERR_MEMORY,
    OFFER_ERR_COUNT
} OfferError;

/* What the client accepts. The offer never goes above it. */
typedef struct OfferLimits {
    int api;
    uint32_t file;
    uint32_t mod;
    uint64_t total;
} OfferLimits;

typedef struct OfferFile {
    char path[OFFER_PATH_SIZE];
    char sha256[65];
    uint32_t size;
    int url_count;
    char *urls[OFFER_MAX_URLS];
} OfferFile;

typedef struct OfferMod {
    char id[64];
    char name[65];
    char version[32];
    int required;
    int sim;
    int file_count;
    OfferFile *files;
} OfferMod;

typedef struct OfferPlugin {
    char id[64];
    char name[65];
    char version[32];
} OfferPlugin;

/* A line of information about the server: a name and a value (the game mode, the map, the rules). */
typedef struct OfferDetail {
    char name[OFFER_DETAIL_NAME];
    char value[OFFER_DETAIL_VALUE];
} OfferDetail;

typedef struct Offer {
    int api;
    OfferStatus status;
    char reason[129];
    /* The message of the day: plain UTF-8 text of at most 256 characters, or an empty text. */
    char motd[OFFER_MOTD_SIZE];
    /* The image of the server: a PNG that the client gets by its hash like a file of a mod. It has no path
     * and no list of addresses. The size is at most OFFER_ICON_MAX. */
    int has_icon;
    char icon_sha256[65];
    uint32_t icon_size;
    /* The lines of information of the server, and the names of the players that are in the game. Both are
     * optional. */
    int detail_count;
    OfferDetail details[OFFER_MAX_DETAILS];
    int player_count;
    char players[OFFER_MAX_PLAYERS][OFFER_PLAYER_NAME];
    int mod_count;
    OfferMod mods[OFFER_MAX_MODS];
    int plugin_count;
    OfferPlugin plugins[OFFER_MAX_PLUGINS];
} Offer;

/* The default limits of the API version 1: 16 MB for a file, 64 MB for a mod, 256 MB in all. */
OfferLimits offer_default_limits(void);

/* Read an offer (JSON text) into "out". Return OFFER_ERR_NONE or the first rule that the text breaks.
 * "out" is empty after an error. The text needs no end byte. */
OfferError offer_parse(const char *json, size_t length, const OfferLimits *limits, Offer *out);

/* Say if a text is an address that an offer may carry (the rules of the field "urls"). The host uses it for
 * the file urls.txt of a mod. */
int offer_url_ok(const char *url);

/* Say if the address passes offer_url_ok and its host is one of GitHub (github.com, raw.githubusercontent.com,
 * release-assets.githubusercontent.com or objects.githubusercontent.com). The host program gives no other
 * address to a client, and the client uses no other. An address with a port is not a GitHub address. */
int offer_url_github(const char *url);

/* Free what offer_parse made. It is safe on an empty offer. */
void offer_free(Offer *offer);

const char *offer_error_text(OfferError error);

#endif /* SR_OFFER_H */
