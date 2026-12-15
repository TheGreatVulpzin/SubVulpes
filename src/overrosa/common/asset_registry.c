/* The registries of new assets.
 *
 * A mod can bring a file that the game does not know, for example sound/siren.wav. The game reaches a
 * sound, a texture or a model by a number, so the new file needs a number from the free range of its
 * table (docs/modular-audit.md). The name of the file in the registry is "<mod id>:<name>", so two
 * mods never take the same name.
 *
 * The number comes from the order of the offer: the mods in the order of the offer, and the new files of
 * one mod in the order of their names. The host and the client run this code on the same list, so they
 * get the same numbers with no number on the wire. A registry that would pass its range refuses the
 * whole offer, so a number never leaves the free range.
 */
#include "asset_registry.h"

#include <stdlib.h>
#include <string.h>

#include "files.h"

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int compare_no_case(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = lower((unsigned char)*a), y = lower((unsigned char)*b);

        if (x != y)
            return x < y ? -1 : 1;
        if (x == 0)
            return 0;
    }
}

void asset_registry_init(AssetRegistry *registry, int first, int capacity)
{
    if (capacity < 0)
        capacity = 0;
    if (capacity > ASSET_REGISTRY_MAX)
        capacity = ASSET_REGISTRY_MAX;
    registry->first = first;
    registry->capacity = capacity;
    registry->count = 0;
    registry->refused = 0;
}

int asset_registry_name_ok(const char *name)
{
    return name != NULL && sr_name_ok(name) && strchr(name, ' ') == NULL;
}

int asset_registry_find(const AssetRegistry *registry, const char *mod, const char *name)
{
    int i;

    if (mod == NULL || name == NULL)
        return -1;
    for (i = 0; i < registry->count; i++)
        if (compare_no_case(registry->entries[i].mod, mod) == 0 && compare_no_case(registry->entries[i].name, name) == 0)
            return registry->entries[i].number;
    return -1;
}

int asset_registry_offer(AssetRegistry *registry, const AssetRegistryName *names, int count)
{
    int i;

    registry->count = 0;
    registry->refused = 0;
    if (names == NULL || count < 0)
        return 0;
    for (i = 0; i < count; i++) {
        AssetRegistryEntry *entry;

        if (!asset_registry_name_ok(names[i].mod) || !asset_registry_name_ok(names[i].name) ||
            asset_registry_find(registry, names[i].mod, names[i].name) >= 0) {
            registry->refused++;
            continue;
        }
        if (registry->count >= registry->capacity) {
            registry->count = 0;
            return -1;
        }
        entry = &registry->entries[registry->count];
        /* asset_registry_name_ok keeps each text below the size of its field. */
        strcpy(entry->mod, names[i].mod);
        strcpy(entry->name, names[i].name);
        entry->number = registry->first + registry->count;
        registry->count++;
    }
    return registry->count;
}

int asset_registry_find_key(const AssetRegistry *registry, const char *key)
{
    char mod[ASSET_REGISTRY_NAME_SIZE];
    const char *separator;
    size_t length;

    if (key == NULL)
        return -1;
    separator = strchr(key, ASSET_REGISTRY_SEPARATOR);
    if (separator == NULL)
        return -1;
    length = (size_t)(separator - key);
    if (length == 0 || length >= sizeof mod)
        return -1;
    memcpy(mod, key, length);
    mod[length] = 0;
    return asset_registry_find(registry, mod, separator + 1);
}

const AssetRegistryEntry *asset_registry_entry(const AssetRegistry *registry, int number)
{
    int index = number - registry->first;

    return index >= 0 && index < registry->count ? &registry->entries[index] : NULL;
}

/* ---- the kinds ---- */

static const char *const base_sounds[] = {
    "44magnum", "submachinegun01", "rifle01", "4cylinder", "tiresqueal", "ricochet01", "ricochet02",
    "ricochet03", "ricochet04", "ricochet05", "ricochet06", "ricochet07", "ricochet08", "carcrash01",
    "carcrash02", "bullethitbody01", "bullethitbody02", "bullethitmetal01", "bullethitmetal02", "glassbreak01",
    "phonering01", "reload01", "shell_hit_cement", "gearshift01", "helicopter02",
};

static const char *const base_textures[] = {
    "font01", "dotmatrixfont", "times", "mouse01", "desert01", "twitter01", "mic",
    "cash_dollar", "cash_five", "cash_ten", "cash_twenty", "cash_fifty", "cash_hundred", "cash_thousand",
    "gen_half_grey", "gen_half_brown", "gen_plain_orange", "gen_plain_green", "gen_grey_disc", "gen_disc",
    "gen_rough_disc",
};

static const char *const base_models[] = {
    "item_ak47", "item_ak47_magazine", "item_m16", "item_m16_magazine", "item_magnum", "item_mp5",
    "item_mp5_magazine", "item_uzi", "item_uzi_magazine", "item_9mm", "item_9mm_magazine", "item_cell_phone",
};

#define COUNT_OF(array) ((int)(sizeof(array) / sizeof((array)[0])))

static const AssetKindInfo kinds[ASSET_KIND_COUNT] = {
    {"sound", ".wav", ASSET_SOUND_FIRST, ASSET_SOUND_TABLE - ASSET_SOUND_FIRST, base_sounds, COUNT_OF(base_sounds)},
    {"texture", ".png", ASSET_TEXTURE_FIRST, ASSET_TEXTURE_END - ASSET_TEXTURE_FIRST, base_textures,
     COUNT_OF(base_textures), ".dds"},
    {"model", ".csm", ASSET_MODEL_FIRST, ASSET_MODEL_TABLE - ASSET_MODEL_FIRST, base_models, COUNT_OF(base_models)},
};

const AssetKindInfo *asset_kind_info(int kind)
{
    return kind >= 0 && kind < ASSET_KIND_COUNT ? &kinds[kind] : NULL;
}

int asset_kind_new_file(int kind, const char *path, char name[ASSET_REGISTRY_NAME_SIZE])
{
    const AssetKindInfo *info = asset_kind_info(kind);
    size_t folder_length, extension_length, length;
    const char *file, *extension;
    int i;

    if (info == NULL || path == NULL)
        return 0;
    folder_length = strlen(info->folder);
    extension_length = strlen(info->extension);
    if (strncmp(path, info->folder, folder_length) != 0 || path[folder_length] != '/')
        return 0;
    file = path + folder_length + 1;
    length = strlen(file);
    if (strchr(file, '/') != NULL)
        return 0;
    /* The main extension, or the alternative one when the kind has it. */
    extension = info->extension;
    if (info->alt_extension != NULL && length > strlen(info->alt_extension) &&
        compare_no_case(file + length - strlen(info->alt_extension), info->alt_extension) == 0) {
        extension = info->alt_extension;
        extension_length = strlen(extension);
    }
    if (length <= extension_length || length - extension_length >= ASSET_REGISTRY_NAME_SIZE ||
        compare_no_case(file + length - extension_length, extension) != 0)
        return 0;
    memcpy(name, file, length - extension_length);
    name[length - extension_length] = 0;
    if (!asset_registry_name_ok(name))
        return 0;
    for (i = 0; i < info->base_count; i++)
        if (compare_no_case(info->base_names[i], name) == 0)
            return 0;
    return 1;
}

typedef struct NamedFile {
    char name[ASSET_REGISTRY_NAME_SIZE];
} NamedFile;

static int compare_named(const void *a, const void *b)
{
    return compare_no_case(((const NamedFile *)a)->name, ((const NamedFile *)b)->name);
}

int asset_registry_build(AssetRegistry *registry, int kind, const AssetRegistryMod *mods, int mod_count)
{
    const AssetKindInfo *info = asset_kind_info(kind);
    AssetRegistryName *names = NULL;
    NamedFile *files = NULL;
    int total = 0, used = 0, result, m, f;

    if (info == NULL) {
        asset_registry_init(registry, 0, 0);
        return 0;
    }
    asset_registry_init(registry, info->first, info->capacity);
    if (mods == NULL || mod_count <= 0)
        return 0;
    for (m = 0; m < mod_count; m++)
        if (mods[m].count > 0)
            total += mods[m].count;
    if (total == 0)
        return 0;
    names = malloc(sizeof *names * (size_t)total);
    files = malloc(sizeof *files * (size_t)total);
    if (names == NULL || files == NULL) {
        free(names);
        free(files);
        return -1;
    }
    for (m = 0; m < mod_count; m++) {
        int start = used;

        for (f = 0; f < mods[m].count; f++) {
            const char *path = (const char *)mods[m].paths + (size_t)f * mods[m].stride;

            if (asset_kind_new_file(kind, path, files[used].name))
                used++;
        }
        qsort(files + start, (size_t)(used - start), sizeof *files, compare_named);
        /* A name that two files hold (name.png and name.dds) is one entry. */
        {
            int kept = start;

            for (f = start; f < used; f++)
                if (kept == start || compare_no_case(files[kept - 1].name, files[f].name) != 0)
                    files[kept++] = files[f];
            used = kept;
        }
        for (f = start; f < used; f++) {
            names[f].mod = mods[m].id;
            names[f].name = files[f].name;
        }
    }
    result = asset_registry_offer(registry, names, used);
    free(names);
    free(files);
    return result;
}
