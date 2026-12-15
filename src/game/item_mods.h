/* The item types that the mods add (slice S3 of docs/modular.md). See item_mods.c. */
#ifndef SR_ITEM_MODS_H
#define SR_ITEM_MODS_H

#include "item_catalog.h"
#include "items.h"

/* Read the item records of the active mods (asset_core) and put them in the item type table, after the base types. The types
 * of an earlier call go away first. A client passes 1: it reads the shared fields only. Return the number of new item types. */
int item_mods_reload(int client);

/* The catalog of the last reload. */
const ItemCatalog *item_mods_catalog(void);

/* The number of "<mod id>:<name>" in the table, or -1. */
int item_mods_find(const char *mod, const char *name);

/* The draw code of a new item type: the number in the registry of models, textures and sounds, or -1 for a type of the base, a
 * type with no such file, or a number that the registry does not hold. */
int item_mods_model(int type);
int item_mods_texture(int type);
int item_mods_sound_fire(int type);

#endif /* SR_ITEM_MODS_H */
