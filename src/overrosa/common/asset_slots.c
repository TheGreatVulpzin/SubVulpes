/* The slots of the asset layer.
 *
 * A slot is one data folder of the game with one file extension, for example "data/block" with
 * ".sbl". A mod holds files at the game paths of the slots. A path that names no slot is never
 * read from a mod.
 */
#include "asset_slots.h"

#include <string.h>

#include "content_file.h"
#include "files.h"

/* The material list of the game holds 128 file materials. */
enum { MAX_MATERIAL_FILES = 128 };

static const AssetSlot slots[] = {
    {"texture", ".png", NULL, ASSET_MAX_NAMES - 1, SLOT_COSMETIC},
    /* A compressed picture, for the registry and for a material of the game. A file of a name that a PNG also has replaces that PNG. */
    {"texture", ".dds", NULL, ASSET_MAX_NAMES - 1, SLOT_COSMETIC},
    {"data/texture", ".png", NULL, MAX_MATERIAL_FILES, SLOT_WORLD_IF_NEW},
    {"data/texture", ".dds", NULL, MAX_MATERIAL_FILES, SLOT_WORLD_IF_NEW},
    {"sound", ".wav", NULL, ASSET_MAX_NAMES - 1, SLOT_COSMETIC},
    {"model", ".csm", NULL, ASSET_MAX_NAMES - 1, SLOT_COSMETIC},
    /* The records of new item types change the simulation, so the slot is a world slot (docs/modular.md, S3). */
    {"items", ".ini", NULL, ASSET_MAX_NAMES - 1, SLOT_WORLD},
    /* The files of content/ hold sections of more than one type (items and vehicles): the same rule, a world slot. */
    {CONTENT_FOLDER, ".ini", NULL, ASSET_MAX_NAMES - 1, SLOT_WORLD},
    {"data", ".sbc", "city.sbc", 1, SLOT_WORLD},
    {"data/building", ".sbb", NULL, ASSET_MAX_NAMES - 1, SLOT_WORLD},
    {"data/block", ".sbl", NULL, ASSET_MAX_NAMES - 1, SLOT_WORLD},
};

/* Compare two ASCII strings with no case, as the file names of Windows do. */
static int equal_no_case(const char *a, const char *b)
{
    for (;; a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;

        if (x >= 'A' && x <= 'Z')
            x = (unsigned char)(x + 32);
        if (y >= 'A' && y <= 'Z')
            y = (unsigned char)(y + 32);
        if (x != y)
            return 0;
        if (x == 0)
            return 1;
    }
}

const AssetSlot *asset_slot_of_path(const char *path)
{
    const char *slash, *file, *dot;
    size_t i, folder_length;

    if (path == NULL)
        return NULL;
    slash = strrchr(path, '/');
    if (slash == NULL)
        return NULL;
    file = slash + 1;
    folder_length = (size_t)(slash - path);
    dot = strrchr(file, '.');
    if (dot == NULL)
        return NULL;
    for (i = 0; i < sizeof slots / sizeof slots[0]; i++) {
        const AssetSlot *slot = &slots[i];

        if (strlen(slot->folder) != folder_length || strncmp(path, slot->folder, folder_length) != 0)
            continue;
        if (!equal_no_case(dot, slot->extension))
            continue;
        if (slot->fixed != NULL ? !equal_no_case(file, slot->fixed) : !sr_name_ok(file))
            continue;
        return slot;
    }
    return NULL;
}

const AssetSlot *asset_slot_of_folder(const char *folder)
{
    size_t i;

    if (folder == NULL)
        return NULL;
    for (i = 0; i < sizeof slots / sizeof slots[0]; i++)
        if (slots[i].fixed == NULL && strcmp(slots[i].folder, folder) == 0)
            return &slots[i];
    return NULL;
}

int asset_slot_count(void)
{
    return (int)(sizeof slots / sizeof slots[0]);
}

const AssetSlot *asset_slot_at(int index)
{
    return index >= 0 && index < asset_slot_count() ? &slots[index] : NULL;
}

int asset_path_is_slot(const char *path)
{
    return asset_slot_of_path(path) != NULL;
}

int asset_path_is_world_slot(const char *path)
{
    const AssetSlot *slot = asset_slot_of_path(path);

    return slot != NULL && slot->world == SLOT_WORLD;
}
