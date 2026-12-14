/* The registries of new assets: a new sound, texture or model of a mod gets a number at run time.
 * See asset_registry.c and docs/modular.md (slice S1). The code has no dependency on the files of the
 * game, so the host, the client and a test program use the same code and get the same numbers. */
#ifndef SR_ASSET_REGISTRY_H
#define SR_ASSET_REGISTRY_H

#include <stddef.h>

#include "content_limits.h"

/* The size of a mod id or of a name, with the final 0. */
#define ASSET_REGISTRY_NAME_SIZE 64
/* A key is "<mod id>:<name>". */
#define ASSET_REGISTRY_KEY_SIZE (ASSET_REGISTRY_NAME_SIZE * 2)
#define ASSET_REGISTRY_SEPARATOR ':'
/* The most entries of one registry. The largest free range (the textures) has this size. */
#define ASSET_REGISTRY_MAX CONTENT_REGISTRY_MAX

/* The free ranges of the tables of the game (docs/modular-audit.md). The base uses the numbers below
 * the first number of each range. The values are in content_limits.h. */
#define ASSET_SOUND_FIRST CONTENT_SOUND_FIRST
#define ASSET_SOUND_TABLE CONTENT_SOUND_TABLE
#define ASSET_TEXTURE_FIRST CONTENT_TEXTURE_FIRST
#define ASSET_TEXTURE_END CONTENT_TEXTURE_REGISTRY_END
#define ASSET_MODEL_FIRST CONTENT_MODEL_FIRST
#define ASSET_MODEL_TABLE CONTENT_MODEL_REGISTRY_END

typedef struct AssetRegistryEntry {
    char mod[ASSET_REGISTRY_NAME_SIZE];
    char name[ASSET_REGISTRY_NAME_SIZE];
    int number;
} AssetRegistryEntry;

typedef struct AssetRegistry {
    int first;
    int capacity;
    int count;
    /* The names that the last offer left out: a bad name or a name that came twice. */
    int refused;
    AssetRegistryEntry entries[ASSET_REGISTRY_MAX];
} AssetRegistry;

/* One name of an offer: the id of the mod and the name of the asset. */
typedef struct AssetRegistryName {
    const char *mod;
    const char *name;
} AssetRegistryName;

/* Make an empty registry for the numbers from "first" to first + capacity - 1. A capacity above
 * ASSET_REGISTRY_MAX or below 0 becomes the nearest limit. */
void asset_registry_init(AssetRegistry *registry, int first, int capacity);

/* Say if a mod id or a name can be part of a key: it passes the file name rule of the game
 * (sr_name_ok) and has no space. */
int asset_registry_name_ok(const char *name);

/* Drop the entries and give a number to each name, in the order of the list. A bad name and a name
 * that the registry has already (no case) are left out and counted in "refused". When more names are
 * good than the registry holds, the registry refuses the whole offer and stays empty. Return the
 * number of entries, or -1 for a full registry. */
int asset_registry_offer(AssetRegistry *registry, const AssetRegistryName *names, int count);

/* The number of "<mod>:<name>" (no case), or -1. */
int asset_registry_find(const AssetRegistry *registry, const char *mod, const char *name);

/* The number of a key "<mod id>:<name>", or -1 for a key that the registry does not hold or that has
 * the wrong form. */
int asset_registry_find_key(const AssetRegistry *registry, const char *key);

/* The entry of a number, or NULL. */
const AssetRegistryEntry *asset_registry_entry(const AssetRegistry *registry, int number);

/* ---- the kinds of asset ---- */

typedef enum AssetKind { ASSET_KIND_SOUND, ASSET_KIND_TEXTURE, ASSET_KIND_MODEL, ASSET_KIND_COUNT } AssetKind;

typedef struct AssetKindInfo {
    const char *folder;
    const char *extension;
    int first;
    int capacity;
    /* The file names of the base in the folder, with no extension. A mod file with such a name replaces
     * a slot of the base and gets no number. */
    const char *const *base_names;
    int base_count;
    /* A second extension for the same names (a compressed picture next to a PNG), or NULL. When a mod holds both files of a name, the
     * file of the main extension is not used: the alternative wins (asset_core_registry_file). */
    const char *alt_extension;
} AssetKindInfo;

/* The folder, the extension, the range and the base names of a kind, or NULL. */
const AssetKindInfo *asset_kind_info(int kind);

/* Say if a game path is a new file of a kind: the folder and the extension of the kind, a good name,
 * and not a base name. "name" gets the name with no extension. */
int asset_kind_new_file(int kind, const char *path, char name[ASSET_REGISTRY_NAME_SIZE]);

/* The files of one mod for asset_registry_build. "paths" points at the first file, each file is
 * "stride" bytes, and each file starts with its game path (a text with a final 0). */
typedef struct AssetRegistryMod {
    const char *id;
    const void *paths;
    size_t stride;
    int count;
} AssetRegistryMod;

/* Set the range of the kind and fill the registry from the mods, in the order of the list: the order of the offer. The
 * new files of one mod go in the order of their names (no case), so the order of the files inside a
 * mod does not change a number. Return as asset_registry_offer, or -1 when the memory fails. */
int asset_registry_build(AssetRegistry *registry, int kind, const AssetRegistryMod *mods, int mod_count);

#endif /* SR_ASSET_REGISTRY_H */
