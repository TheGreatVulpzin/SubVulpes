/* The slots of the asset layer: the folders and file kinds that a mod may replace or add to.
 * See asset_slots.c. The code here has no dependency on the files of the game, so the code that
 * checks an offer and a test program can use it. */
#ifndef SR_ASSET_SLOTS_H
#define SR_ASSET_SLOTS_H

/* How a slot counts for the simulation. */
enum { SLOT_COSMETIC, SLOT_WORLD, SLOT_WORLD_IF_NEW };

typedef struct AssetSlot {
    const char *folder;
    const char *extension;
    /* A slot with a fixed file name holds one file. The others hold any file with the extension. */
    const char *fixed;
    /* The most names that a list of this slot may hold. The tables that the names fill are this size. */
    int max_names;
    int world;
} AssetSlot;

/* The most names of a name list, and the number of lists. */
enum { ASSET_MAX_NAMES = 1024, ASSET_MAX_LISTS = 8 };

/* The slot of a game path such as "texture/desert01.png", or NULL. The path is a folder, a slash and
 * a file name that passes sr_name_ok (or the fixed name of the slot), with the extension of the slot. */
const AssetSlot *asset_slot_of_path(const char *path);

/* The slot of a folder that holds any file with an extension, or NULL (a fixed slot has no list). */
const AssetSlot *asset_slot_of_folder(const char *folder);

/* The slots, in table order. */
int asset_slot_count(void);
const AssetSlot *asset_slot_at(int index);

/* Say if a game path names a slot, and if the slot is a world slot (the city, a building or a block).
 * The second answer is by the name only: a material picture needs a look at the game files. */
int asset_path_is_slot(const char *path);
int asset_path_is_world_slot(const char *path);

#endif /* SR_ASSET_SLOTS_H */
