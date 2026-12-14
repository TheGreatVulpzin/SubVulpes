/* The core of the asset layer: which file a game path gives, and which names a slot folder holds.
 *
 * The core has no dependency on the game. It reads the disk only through the functions of an
 * AssetFs, so a test program can give it a fake disk. The game gives it the real disk (assets.c).
 * See assets.c for the layers.
 */
#ifndef SR_ASSET_CORE_H
#define SR_ASSET_CORE_H

#include <stddef.h>

#include "asset_registry.h"
#include "asset_slots.h"

/* The mod API that this build supports. A mod needs min_api in its manifest not above this number. */
#define ASSET_API 2
#define ASSET_MAX_MODS CONTENT_MAX_MODS
#define ASSET_MAX_ENTRIES CONTENT_SESSION_FILES
#define ASSET_PATH_SIZE 192
#define ASSET_NAME_SIZE 64
#define ASSET_MOD_ROOT "overrosa/mods"
#define ASSET_CACHE_ROOT "overrosa/cache"
#define ASSET_HASH_SIZE 64

/* One file of a session mod: a game path and the SHA-256 of the file (64 lower case hex digits).
 * The file is in the cache under that name. */
typedef struct AssetEntry {
    const char *path;
    const char *hash;
} AssetEntry;

/* The disk. Every path is relative to the folder of the game. */
typedef struct AssetFs {
    void *context;
    /* Return 1 when a file or a folder with this path exists. */
    int (*exists)(void *context, const char *path);
    /* Read a small text file into "text" (a final 0 is added). Return the length, or -1 when the
     * file is missing or does not fit in "size". */
    int (*read_text)(void *context, const char *path, char *text, int size);
    /* Call visit(user, name) for each file (not folder) in a folder. */
    void (*list)(void *context, const char *folder, void (*visit)(void *user, const char *name), void *user);
} AssetFs;

/* Set the disk and drop every mod and every session. */
void asset_core_init(const AssetFs *fs);

/* The local layer: the folders under overrosa/mods/. A mod is valid when its folder holds a manifest
 * (mod.ini) with an id that is the name of the folder and a min_api from 1 up to ASSET_API, and has
 * no scripts folder. The core lists the files of each valid mod once, here, so a later lookup does
 * not touch the disk. Return the number of mods that are active. */
int asset_core_mods_set(const char *const *ids, int count);

/* The same, with the ids read from overrosa/mods/active.txt (one for each line, # starts a comment). */
int asset_core_mods_load(void);

int asset_core_mod_count(void);
const char *asset_core_mod_id(int index);

/* The session layer: the mods that a server offers, with the files in the cache by hash. Begin a
 * session (this drops an earlier one), add the mods in order, end it when the player leaves. A path
 * that names no slot, or a hash that is not 64 lower case hex digits, leaves an entry out. */
void asset_core_session_begin(void);
int asset_core_session_add(const char *id, const AssetEntry *entries, int count);
void asset_core_session_end(void);
int asset_core_session_active(void);
int asset_core_session_mod_count(void);

/* A number that grows each time the layers change. */
unsigned asset_core_generation(void);

/* The path to read for a game path such as "texture/desert01.png". The first layer that has the
 * file wins: the session mods (last first), the local mods (last first), then the game file, which
 * is the game path itself. A game path that names no slot is never replaced. Return 1 when a mod
 * file is chosen, 0 for the game file, and -1 when the result does not fit in "size". */
int asset_core_path(const char *path, char *out, size_t size);

/* Say if a game path is a world file: the city, a building or a block, or a material picture that
 * the game does not have. A world file changes the simulation. */
int asset_core_is_world_path(const char *path);

/* One file of a mod: the id of the mod, the game path, and the path of the bytes on the disk (the cache for a session mod). */
typedef struct AssetFileRef {
    char mod[ASSET_NAME_SIZE];
    char path[ASSET_PATH_SIZE];
    char file[ASSET_PATH_SIZE];
} AssetFileRef;

/* The files of a world slot folder (for example "items") in the order that the server and the client both use: the mods in the
 * order of the offer, the files of a mod by name (no case). While a session is on only the session mods count, as for the names
 * of a world slot. A file of a session mod that is not in the cache is left out. Return the number of files, at most "max". */
int asset_core_files(const char *folder, AssetFileRef *out, int max);

/* Add to a name list the names that only the mods hold for a slot folder. "names" holds "count"
 * names of ASSET_NAME_SIZE bytes (the names of the game files, with the extension). A name that the
 * list holds already is left out, with no case. The new names of one mod are sorted, the local mods
 * come before the session mods, and the list never grows past "max". While a session is on, the
 * local mods add nothing to a world slot. Return the new count. */
int asset_core_add_names(const AssetSlot *slot, char (*names)[ASSET_NAME_SIZE], int count, int max);

/* The registries of new assets (asset_registry.h). A new file of a mod in the sound, texture or model
 * folder gets a number. Without a session the numbers come from the local mods. In a session they come
 * from the whole offer (asset_core_session_order), and the local mods add no number. */

/* Give the numbers of the session from the whole offer: every mod in the order of the offer, also a mod
 * that the player did not take, so a choice on the consent screen never moves a number. Call it after
 * asset_core_session_begin. Return 1, or 0 when a registry refused the offer: that kind then has no new
 * asset. */
int asset_core_session_order(const AssetRegistryMod *mods, int count);

/* The registry of a kind (AssetKind), or NULL. */
const AssetRegistry *asset_core_registry(int kind);

/* The file to read for a number of a registry: the file of the mod that the entry names, not the file of
 * the mod that wins the game path. Return 1 when the mod is active and has the file, 0 when it has no
 * file (a mod that the player did not take, or a number with no entry), and -1 when "out" is too small. */
int asset_core_registry_file(int kind, int number, char *out, size_t size);

#endif /* SR_ASSET_CORE_H */
