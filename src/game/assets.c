/* The asset layer, on the side of the game.
 *
 * The game reads its data from fixed folders. A slot is one such folder with one file extension,
 * for example "data/block" with ".sbl". A mod holds files at the same game paths. For a game path
 * that names a slot, the layer gives the file of the first layer that has it:
 *
 *   1. the session layer: the mods that the server of this session offers. The files are in the
 *      cache, named by their SHA-256 (overrosa/cache/<hash>).
 *   2. the local layer: the mods of the player, folders under overrosa/mods/.
 *   3. the game files.
 *
 * A mod has no other power: the layer does not read paths that name no slot, and a file name must
 * pass sr_name_ok. The files of a mod go through the same readers as the game files.
 *
 * The rules are in asset_core.c, which does not know the game. This file gives the core the real
 * disk and puts the names of the core into the name lists of the game. It is the same code as the
 * assets.c of OverRosa. See docs/overrosa-base.md, step 5.
 *
 * Without SV_OVERROSA_COMPAT the layer is not built: every path is the game file, as before.
 */
#include <io.h>
#include <stdio.h>
#include <string.h>

#include "files.h"
#include "sr_os.h"
#include "sr_runtime.h"

#ifdef SV_OVERROSA_COMPAT

/* The full interface of the vendored layer. It includes asset_core.h, asset_slots.h and asset_registry.h. */
#include "../overrosa/common/assets.h"

/* ---- the real disk ---- */

static int real_exists(void *context, const char *path)
{
    struct _finddata64i32_t found;
    intptr_t handle = os_findfirst64i32(path, &found);

    (void)context;
    if (handle == -1)
        return 0;
    os_findclose(handle);
    return 1;
}

static int real_read_text(void *context, const char *path, char *text, int size)
{
    void *file = os_fopen(path, "rb");
    size_t got;

    (void)context;
    if (file == NULL)
        return -1;
    got = os_fread(text, 1, (size_t)size - 1, file);
    os_fclose(file);
    if (got >= (size_t)size - 1)
        return -1;
    text[got] = 0;
    return (int)got;
}

static void real_list(void *context, const char *folder, void (*visit)(void *user, const char *name), void *user)
{
    struct _finddata64i32_t found;
    char pattern[ASSET_PATH_SIZE];
    intptr_t handle;
    int length = snprintf(pattern, sizeof pattern, "%s/*", folder);

    (void)context;
    if (length < 0 || (size_t)length >= sizeof pattern)
        return;
    handle = os_findfirst64i32(pattern, &found);
    while (handle != -1) {
        if (!(found.attrib & _A_SUBDIR))
            visit(user, found.name);
        if (os_findnext64i32(handle, &found) != 0)
            break;
    }
    os_findclose(handle);
}

static const AssetFs real_fs = {NULL, real_exists, real_read_text, real_list};
static int started;

/* The core takes the real disk at the first call. */
static void start(void)
{
    if (!started) {
        asset_core_init(&real_fs);
        started = 1;
    }
}

/* ---- the calls of the game ---- */

int asset_path(const char *path, char *out, size_t size)
{
    start();
    return asset_core_path(path, out, size);
}

void *asset_open(const char *path)
{
    char chosen[ASSET_PATH_SIZE];

    if (asset_path(path, chosen, sizeof chosen) < 0)
        return NULL;
    return os_fopen(chosen, "rb");
}

int asset_is_world_path(const char *path)
{
    start();
    return asset_core_is_world_path(path);
}

int asset_list(const char *folder, int list)
{
    static char names[ASSET_MAX_NAMES][ASSET_NAME_SIZE];
    FileListSlot *slots;
    const AssetSlot *slot;
    char pattern[ASSET_PATH_SIZE];
    int length, count, i;

    start();
    if (folder == NULL || list < 0 || list >= ASSET_MAX_LISTS)
        return -1;
    slot = asset_slot_of_folder(folder);
    if (slot == NULL)
        return -1;
    length = snprintf(pattern, sizeof pattern, "%s/*%s", folder, slot->extension);
    if (length < 0 || (size_t)length >= sizeof pattern)
        return -1;
    /* The names of the game files, then the names that only the mods hold. */
    listfiles(pattern, list, 0);
    slots = &sr_data_filelist.list[list];
    count = slots->count > slot->max_names ? slot->max_names : slots->count;
    for (i = 0; i < count; i++)
        memcpy(names[i], slots->name[i], ASSET_NAME_SIZE);
    count = asset_core_add_names(slot, names, count, slot->max_names);
    for (i = 0; i < count; i++)
        memcpy(slots->name[i], names[i], ASSET_NAME_SIZE);
    slots->count = count;
    ((char *)slots->name)[count * ASSET_NAME_SIZE] = 0;
    removeflieextentions(list);
    return count;
}

unsigned asset_names_signature(const char *folder)
{
    const FileListSlot *names = &sr_data_filelist.list[ASSET_MAX_LISTS - 1];
    unsigned hash = 2166136261u;
    int count = asset_list(folder, ASSET_MAX_LISTS - 1), i;

    if (count < 0)
        return 0;
    for (i = 0; i < count; i++) {
        const unsigned char *name = (const unsigned char *)names->name[i];

        for (; *name; name++)
            hash = (hash ^ *name) * 16777619u;
        hash = (hash ^ 0xffu) * 16777619u;
    }
    return hash ^ (unsigned)count;
}

int asset_mods_set(const char *const *ids, int count)
{
    start();
    return asset_core_mods_set(ids, count);
}

int asset_mods_load(void)
{
    start();
    return asset_core_mods_load();
}

int asset_mod_count(void)
{
    start();
    return asset_core_mod_count();
}

const char *asset_mod_id(int index)
{
    start();
    return asset_core_mod_id(index);
}

void asset_session_begin(void)
{
    start();
    asset_core_session_begin();
}

int asset_session_add(const char *id, const AssetEntry *entries, int count)
{
    start();
    return asset_core_session_add(id, entries, count);
}

void asset_session_end(void)
{
    start();
    asset_core_session_end();
}

int asset_session_active(void)
{
    start();
    return asset_core_session_active();
}

int asset_session_mod_count(void)
{
    start();
    return asset_core_session_mod_count();
}

unsigned asset_generation(void)
{
    start();
    return asset_core_generation();
}

#else /* SV_OVERROSA_COMPAT */

/* No mod layer: every path is the game file. The loaders still call these two calls. */

void *asset_open(const char *path)
{
    return os_fopen(path, "rb");
}

int asset_list(const char *folder, int list)
{
    char pattern[256];
    int length;

    if (folder == NULL || list < 0 || list >= 8)
        return -1;
    length = snprintf(pattern, sizeof pattern, "%s/*.*", folder);
    if (length < 0 || (size_t)length >= sizeof pattern)
        return -1;
    listfiles(pattern, list, 0);
    removeflieextentions(list);
    return sr_data_filelist.list[list].count;
}

#endif /* SV_OVERROSA_COMPAT */
