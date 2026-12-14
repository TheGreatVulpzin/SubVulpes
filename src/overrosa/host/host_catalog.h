/* The catalog of a host: the mods in a folder, checked, with the hash of each file. The offer writer
 * (host_offer.c) and the HTTP handlers (host_http.c) read it. The catalog needs no game file. It
 * reads the disk only through a HostFs, so a test program can give it a fake disk. */
#ifndef SR_HOST_CATALOG_H
#define SR_HOST_CATALOG_H

#include <stddef.h>
#include <stdint.h>

#include "mod_manifest.h"
#include "offer.h"

#define HOST_MAX_ISSUES 24
#define HOST_ISSUE_SIZE 160
#define HOST_MAX_DEPTH 4

/* The disk of the host. Every path is relative to a root that the caller gives to host_catalog_scan. */
typedef struct HostFs {
    void *context;
    /* Call visit(user, name, is_folder) for each entry of a folder. A missing folder has no entries. */
    void (*list)(void *context, const char *folder,
                 void (*visit)(void *user, const char *name, int is_folder), void *user);
    /* Read a whole file. Return a buffer that the caller frees with free(), and set "size". Return
     * NULL when the file is missing or longer than "max". A file of 0 bytes gives a buffer of 1 byte
     * and size 0. */
    unsigned char *(*read_file)(void *context, const char *path, size_t max, size_t *size);
} HostFs;

/* An override of a mod from the config of the server. It sets the final required mark and adds
 * download addresses, so the owner of the server does not rewrite mod.ini or urls.txt. */
typedef struct HostModOverride {
    /* The id of the mod (the name of its folder). */
    const char *id;
    /* The final required mark: 1 required, 0 optional, -1 keep the value of mod.ini. */
    int required;
    /* Extra addresses, one "path url" string each, as the lines of urls.txt. */
    const char *const *urls;
    int url_count;
} HostModOverride;

typedef struct HostFile {
    char path[OFFER_PATH_SIZE];
    char sha256[65];
    uint32_t size;
    /* The addresses of the file (urls.txt of the mod), allocated with malloc. */
    int url_count;
    char *urls[OFFER_MAX_URLS];
} HostFile;

typedef struct HostMod {
    char folder[64];
    char id[64];
    char name[65];
    char version[32];
    int required;
    /* The lowest API that the mod needs (mod.ini). The offer says the highest of its mods. */
    int min_api;
    /* 1 when the mod holds a world file: the server must load the same files. */
    int sim;
    int file_count;
    uint64_t bytes;
    HostFile *files;
} HostMod;

typedef struct HostCatalog {
    char root[192];
    int mod_count;
    HostMod mods[OFFER_MAX_MODS];
    uint64_t bytes;
    /* Why a folder or a file was left out. One text for each case, for the log of the host. */
    int issue_count;
    char issues[HOST_MAX_ISSUES][HOST_ISSUE_SIZE];
} HostCatalog;

/* Read every mod folder under "root" (the folder that holds the mod folders). A mod is a folder with
 * a mod.ini. The folders are sorted by name, and the order is the order of the layers. A mod that
 * breaks a rule is left out with an issue. The rules:
 *   - the manifest has an id that is the name of the folder, and a min_api from 1 up to ASSET_API,
 *   - a mod has no scripts folder,
 *   - the name and the version are plain UTF-8 (the id is a plain name),
 *   - each file is inside the limits (the file, the mod, all the mods),
 *   - the content of each file has the type of its slot (PNG, WAV, CSMo),
 *   - a mod with a world file says required=1 in its manifest.
 * A file urls.txt may list addresses for the files: one line for each address, the path of the file, a
 * space and the address (at most 4 for a file). A line that breaks the rules is ignored with an issue.
 * An override sets the final required mark of a mod and adds addresses, as urls.txt does. An override
 * that names no mod, or an address of an override that names no file or breaks the rules, is ignored
 * with an issue. A file that names no slot (for example a readme) is ignored with an issue. More than
 * OFFER_MAX_MODS mods, or more than OFFER_MAX_FILES files in a mod, leave the rest out with an issue.
 * Return the number of mods in the catalog. */
int host_catalog_scan(HostCatalog *catalog, const HostFs *fs, const char *root, const OfferLimits *limits,
                      const HostModOverride *overrides, int override_count);

/* The same scan. With "deep" set to 1, each file also goes through the full check of its type
 * (host_content_problem), so a file that the client would refuse is left out with an issue. */
int host_catalog_scan_deep(HostCatalog *catalog, const HostFs *fs, const char *root, const OfferLimits *limits, int deep,
                           const HostModOverride *overrides, int override_count);

void host_catalog_free(HostCatalog *catalog);

/* A hash of the world files of a catalog: the path and the hash of each city, building and block file, mod by
 * mod in the order of the catalog. Two catalogs with the same world give the same text. A server compares it
 * with the one of the world that it loaded, because it cannot change its world while it runs. "out" gets 64 hex
 * digits and a final 0. */
void host_catalog_world_hash(const HostCatalog *catalog, char out[65]);

/* Say if a text is plain UTF-8 with no control character. */
int host_text_ok(const char *text);

/* The file of a mod that has this hash, or NULL. "mod" gets the mod of the file. */
const HostFile *host_catalog_find(const HostCatalog *catalog, const char *sha256, const HostMod **mod);

/* The check of the content of a file by its slot: a PNG signature for a texture, a RIFF and WAVE
 * header for a sound, "CSMo" for a model. A map file needs only 1 byte or more. Return 1 when the
 * file passes. "path" is a game path that names a slot. */
int host_content_ok(const char *path, const unsigned char *data, size_t size);

/* The full check of the content of a file: the rules that the client uses when it loads a model, a sound or a
 * picture (media_check.h) and for a map file (map_check.h). Return NULL when the file is good, or a short text that says
 * what is wrong. "path" is a game path that names a slot. */
/* Read a file as a client gets it. A file of item records (items/<file>.ini) has the keys of the server group cut out
 * (D9 of docs/modular.md): the offer, the hash and the download all use these bytes, and the game of the server reads
 * the whole file from its own disk. Every other file is read as it is. "path" is the path on the disk. */
unsigned char *host_read_for_client(const HostFs *fs, const char *path, size_t max, size_t *size);

const char *host_content_problem(const char *path, const unsigned char *data, size_t size);

#endif /* SR_HOST_CATALOG_H */
