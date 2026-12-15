/* The asset layer: the files that the game reads from its data folders, and the mods that can
 * replace them. The rules are in asset_core.c. This file is the game side: the real disk and the
 * name lists of the game. */
#ifndef SR_ASSETS_H
#define SR_ASSETS_H

#include <stddef.h>

#include "asset_core.h"

/* The layers, from the top. The session layer holds the mods that the server of the current
 * session offers (files in the cache, by hash). The local layer holds the mods of the player
 * (folders in overrosa/mods). Then come the files of the game. Inside a layer, a later mod wins. */

/* Give the path of the file to read for a game path such as "texture/desert01.png". A game path
 * that names no slot is never replaced. Return 1 when a mod file is chosen, 0 for the game file,
 * and -1 when the result does not fit in "size". */
int asset_path(const char *path, char *out, size_t size);

/* Open the file of asset_path for binary reading. Return NULL when it does not open. */
void *asset_open(const char *path);

/* Fill list number "list" with the names of a slot folder ("data/block", "data/texture" and the
 * others), with no extension. The names of the game files come first, sorted, then the names that
 * only the mods hold, local mods first and then session mods, each in order of the mods. So a mod
 * never changes the position of a game file. Return the number of names, or -1 for a folder that
 * is not a slot folder. */
int asset_list(const char *folder, int list);

/* The local layer: set the active mods, from the first to the last. A mod that is not valid is
 * left out. Return the number of mods that are active. */
int asset_mods_set(const char *const *ids, int count);

/* Set the local mods from the list file overrosa/mods/active.txt (one id for each line). A missing
 * file means no mods. Return the number of mods that are active. */
int asset_mods_load(void);

int asset_mod_count(void);
const char *asset_mod_id(int index);

/* The session layer. Begin a session (this drops the mods of an earlier one), add the mods of the
 * offer in order, and end the session when the player leaves the server. Return 1 when a mod is
 * added. An entry with a path that names no slot, or with a bad hash, is left out. While a
 * session is on, the world files of the local mods are not used (see asset_is_world_path). */
void asset_session_begin(void);
int asset_session_add(const char *id, const AssetEntry *entries, int count);
void asset_session_end(void);
int asset_session_active(void);
int asset_session_mod_count(void);

/* Say if a game path is a world file: the city, a building or a block, or a material picture that
 * the game does not have. A world file changes the simulation, so a mod may give it only when the
 * server offers it. All other slots are cosmetic. */
int asset_is_world_path(const char *path);

/* A number that grows each time the layers change (a set of mods, a session). A loader can keep
 * it to know that the files may have changed. */
unsigned asset_generation(void);

/* A number made from the names of a slot folder as asset_list gives them: the same names in the same
 * order give the same number. It uses the last name list. Return 0 for a folder that is not a slot
 * folder. */
unsigned asset_names_signature(const char *folder);

#endif /* SR_ASSETS_H */
