/* The core of the asset layer. See asset_core.h.
 *
 * The local mods are folders under overrosa/mods/. When the mods change, the core lists the
 * files of each valid mod once and keeps them as a sorted table of game paths. A lookup is a search
 * in that table: it does not open a file and it does not list a folder. The session mods are
 * tables of game paths with the hash of each file. A path is compared with no case, as the file
 * names of Windows are.
 */
#include "asset_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "mod_manifest.h"

enum { INI_SIZE = 2048, ACTIVE_SIZE = 2048 };

typedef struct IndexEntry {
    char path[ASSET_PATH_SIZE];
} IndexEntry;

typedef struct LocalMod {
    char id[ASSET_NAME_SIZE];
    IndexEntry *files;
    int count;
    int capacity;
} LocalMod;

typedef struct SessionEntry {
    char path[ASSET_PATH_SIZE];
    char hash[ASSET_HASH_SIZE + 1];
} SessionEntry;

typedef struct SessionMod {
    char id[ASSET_NAME_SIZE];
    SessionEntry *entries;
    int count;
} SessionMod;

static AssetFs fs;
static LocalMod local[ASSET_MAX_MODS];
static int local_total;
static SessionMod session[ASSET_MAX_MODS];
static int session_total;
static int session_on;
static unsigned generation;
static AssetRegistry registries[ASSET_KIND_COUNT];

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* Compare two ASCII texts with no case. */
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

/* Say if a text starts with a prefix, with no case. */
static int starts_with_no_case(const char *text, const char *prefix, size_t length)
{
    size_t i;

    for (i = 0; i < length; i++)
        if (lower((unsigned char)text[i]) != lower((unsigned char)prefix[i]) || text[i] == 0)
            return 0;
    return 1;
}

/* The first member of IndexEntry and of SessionEntry is the path. */
static int compare_paths(const void *a, const void *b)
{
    return compare_no_case((const char *)a, (const char *)b);
}

/* Compare two names byte by byte, as the lists of the game do. */
static int compare_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static int give(char *out, size_t size, const char *text)
{
    int length = snprintf(out, size, "%s", text);

    return length >= 0 && (size_t)length < size;
}

static void free_local(void)
{
    int i;

    for (i = 0; i < local_total; i++)
        free(local[i].files);
    memset(local, 0, sizeof local);
    local_total = 0;
}

static void free_session(void)
{
    int i;

    for (i = 0; i < session_total; i++)
        free(session[i].entries);
    memset(session, 0, sizeof session);
    session_total = 0;
}

/* Empty registries with the ranges of the kinds. */
static void clear_registries(void)
{
    int kind;

    for (kind = 0; kind < ASSET_KIND_COUNT; kind++)
        asset_registry_build(&registries[kind], kind, NULL, 0);
}

/* The numbers of the local mods, in the order of the mods. */
static void registries_from_local(void)
{
    AssetRegistryMod mods[ASSET_MAX_MODS];
    int i, kind;

    for (i = 0; i < local_total; i++) {
        mods[i].id = local[i].id;
        mods[i].paths = local[i].files;
        mods[i].stride = sizeof *local[i].files;
        mods[i].count = local[i].count;
    }
    for (kind = 0; kind < ASSET_KIND_COUNT; kind++)
        asset_registry_build(&registries[kind], kind, mods, local_total);
}

void asset_core_init(const AssetFs *disk)
{
    free_local();
    free_session();
    session_on = 0;
    fs = *disk;
    clear_registries();
    generation++;
}

unsigned asset_core_generation(void)
{
    return generation;
}

/* ---- the local mods ---- */

typedef struct Scan {
    LocalMod *mod;
    const AssetSlot *slot;
} Scan;

static void scan_visit(void *user, const char *name)
{
    Scan *scan = user;
    char path[ASSET_PATH_SIZE];
    int length = snprintf(path, sizeof path, "%s/%s", scan->slot->folder, name);

    if (length < 0 || (size_t)length >= sizeof path || !asset_slot_of_path(path) || scan->mod->count >= ASSET_MAX_ENTRIES)
        return;
    if (scan->mod->count >= scan->mod->capacity) {
        int capacity = scan->mod->capacity ? scan->mod->capacity * 2 : 32;
        IndexEntry *grown = realloc(scan->mod->files, (size_t)capacity * sizeof *grown);

        if (grown == NULL)
            return;
        scan->mod->files = grown;
        scan->mod->capacity = capacity;
    }
    strcpy(scan->mod->files[scan->mod->count++].path, path);
}

/* List the files of a mod once and sort them by path. */
static void scan_mod(LocalMod *mod)
{
    int i;

    for (i = 0; i < asset_slot_count(); i++) {
        Scan scan;
        char folder[ASSET_PATH_SIZE];
        int length, j;

        /* A folder with two slots (two extensions) is listed once: the visit takes every file that any slot of the folder names. */
        for (j = 0; j < i; j++)
            if (strcmp(asset_slot_at(j)->folder, asset_slot_at(i)->folder) == 0)
                break;
        if (j < i)
            continue;
        scan.mod = mod;
        scan.slot = asset_slot_at(i);
        length = snprintf(folder, sizeof folder, "%s/%s/%s", ASSET_MOD_ROOT, mod->id, scan.slot->folder);
        if (length > 0 && (size_t)length < sizeof folder)
            fs.list(fs.context, folder, scan_visit, &scan);
    }
    qsort(mod->files, (size_t)mod->count, sizeof *mod->files, compare_paths);
}

/* Cut the spaces at both ends of a text in place. Return the start. */
static char *trim(char *text)
{
    char *end;

    while (*text == ' ' || *text == '\t')
        text++;
    end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        end--;
    *end = 0;
    return text;
}

/* A mod is valid when its folder holds a manifest (mod.ini) with an id that is the name of the
 * folder and a min_api from 1 up to ASSET_API, and when it has no scripts folder. */
static int mod_valid(const char *id)
{
    char path[ASSET_PATH_SIZE], text[INI_SIZE];
    ModManifest manifest;
    int length;

    if (!sr_name_ok(id))
        return 0;
    length = snprintf(path, sizeof path, "%s/%s/mod.ini", ASSET_MOD_ROOT, id);
    if (length < 0 || (size_t)length >= sizeof path || fs.read_text(fs.context, path, text, sizeof text) < 0)
        return 0;
    if (!mod_manifest_parse(text, &manifest) || strcmp(manifest.id, id) != 0 || manifest.min_api < 1 ||
        manifest.min_api > ASSET_API)
        return 0;
    length = snprintf(path, sizeof path, "%s/%s/scripts", ASSET_MOD_ROOT, id);
    return length > 0 && (size_t)length < sizeof path && !fs.exists(fs.context, path);
}

int asset_core_mods_set(const char *const *ids, int count)
{
    int i, k;

    generation++;
    free_local();
    for (i = 0; i < count && local_total < ASSET_MAX_MODS; i++) {
        if (ids[i] == NULL || !mod_valid(ids[i]))
            continue;
        for (k = 0; k < local_total; k++)
            if (compare_no_case(local[k].id, ids[i]) == 0)
                break;
        if (k < local_total)
            continue;
        strcpy(local[local_total].id, ids[i]);
        scan_mod(&local[local_total]);
        local_total++;
    }
    if (!session_on)
        registries_from_local();
    return local_total;
}

int asset_core_mods_load(void)
{
    char text[ACTIVE_SIZE];
    const char *ids[ASSET_MAX_MODS];
    int count = 0;
    char *line, *next;

    if (fs.read_text(fs.context, ASSET_MOD_ROOT "/active.txt", text, sizeof text) < 0)
        return asset_core_mods_set(ids, 0);
    for (line = text; line != NULL && count < ASSET_MAX_MODS; line = next) {
        char *id;

        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        id = trim(line);
        if (*id == 0 || *id == '#' || *id == ';')
            continue;
        ids[count++] = id;
    }
    return asset_core_mods_set(ids, count);
}

int asset_core_mod_count(void)
{
    return local_total;
}

const char *asset_core_mod_id(int index)
{
    return index >= 0 && index < local_total ? local[index].id : NULL;
}

/* ---- the session mods ---- */

static int hash_ok(const char *hash)
{
    int i;

    if (hash == NULL || strlen(hash) != ASSET_HASH_SIZE)
        return 0;
    for (i = 0; i < ASSET_HASH_SIZE; i++)
        if (!((hash[i] >= '0' && hash[i] <= '9') || (hash[i] >= 'a' && hash[i] <= 'f')))
            return 0;
    return 1;
}

void asset_core_session_begin(void)
{
    generation++;
    free_session();
    session_on = 1;
    clear_registries();
}

void asset_core_session_end(void)
{
    generation++;
    free_session();
    session_on = 0;
    registries_from_local();
}

int asset_core_session_active(void)
{
    return session_on;
}

int asset_core_session_mod_count(void)
{
    return session_total;
}

int asset_core_session_add(const char *id, const AssetEntry *entries, int count)
{
    SessionMod *mod;
    SessionEntry *kept;
    int i, k;

    if (!session_on || session_total >= ASSET_MAX_MODS || id == NULL || !sr_name_ok(id) || count < 0 ||
        count > ASSET_MAX_ENTRIES)
        return 0;
    for (k = 0; k < session_total; k++)
        if (compare_no_case(session[k].id, id) == 0)
            return 0;
    kept = malloc(sizeof *kept * (size_t)(count > 0 ? count : 1));
    if (kept == NULL)
        return 0;
    for (i = 0, k = 0; i < count; i++) {
        if (entries[i].path == NULL || strlen(entries[i].path) >= sizeof kept[k].path ||
            asset_slot_of_path(entries[i].path) == NULL || !hash_ok(entries[i].hash))
            continue;
        strcpy(kept[k].path, entries[i].path);
        strcpy(kept[k].hash, entries[i].hash);
        k++;
    }
    qsort(kept, (size_t)k, sizeof *kept, compare_paths);
    generation++;
    mod = &session[session_total++];
    strcpy(mod->id, id);
    mod->entries = kept;
    mod->count = k;
    return 1;
}

/* ---- the lookups ---- */

int asset_core_is_world_path(const char *path)
{
    const AssetSlot *slot = asset_slot_of_path(path);

    if (slot == NULL || slot->world == SLOT_COSMETIC)
        return 0;
    if (slot->world == SLOT_WORLD)
        return 1;
    /* A material picture that the game has is cosmetic. A new one adds a material. */
    return !fs.exists(fs.context, path);
}

int asset_core_path(const char *path, char *out, size_t size)
{
    int i;

    if (!give(out, size, path != NULL ? path : ""))
        return -1;
    if (asset_slot_of_path(path) == NULL)
        return 0;
    for (i = session_total - 1; i >= 0; i--) {
        const SessionEntry *entry = bsearch(path, session[i].entries, (size_t)session[i].count, sizeof *session[i].entries,
                                            compare_paths);
        char cache_path[ASSET_PATH_SIZE];
        int length;

        if (entry == NULL)
            continue;
        length = snprintf(cache_path, sizeof cache_path, "%s/%s", ASSET_CACHE_ROOT, entry->hash);
        if (length < 0 || (size_t)length >= sizeof cache_path || !fs.exists(fs.context, cache_path))
            continue;
        return give(out, size, cache_path) ? 1 : -1;
    }
    if (session_on && asset_core_is_world_path(path))
        return 0;
    for (i = local_total - 1; i >= 0; i--) {
        char mod_path[ASSET_PATH_SIZE];
        int length;

        if (bsearch(path, local[i].files, (size_t)local[i].count, sizeof *local[i].files, compare_paths) == NULL)
            continue;
        length = snprintf(mod_path, sizeof mod_path, "%s/%s/%s", ASSET_MOD_ROOT, local[i].id, path);
        if (length < 0 || (size_t)length >= sizeof mod_path)
            continue;
        return give(out, size, mod_path) ? 1 : -1;
    }
    return 0;
}

/* ---- the name lists ---- */

/* Add the files of one folder of a sorted table of paths to a list. Return the new count. */
static int add_from_paths(const char *const *paths, int total, size_t stride, const AssetSlot *slot,
                          char (*names)[ASSET_NAME_SIZE], int count, int max)
{
    size_t folder_length = strlen(slot->folder);
    int first = count, i, k;

    for (i = 0; i < total && count < max; i++) {
        const char *path = (const char *)((const char *)paths + (size_t)i * stride);
        const char *name;

        if (!starts_with_no_case(path, slot->folder, folder_length) || path[folder_length] != '/' ||
            strchr(path + folder_length + 1, '/') != NULL)
            continue;
        name = path + folder_length + 1;
        if (strlen(name) >= ASSET_NAME_SIZE)
            continue;
        for (k = 0; k < count; k++)
            if (compare_no_case(names[k], name) == 0)
                break;
        if (k < count)
            continue;
        strcpy(names[count++], name);
    }
    qsort(names[first], (size_t)(count - first), ASSET_NAME_SIZE, compare_names);
    return count;
}

int asset_core_add_names(const AssetSlot *slot, char (*names)[ASSET_NAME_SIZE], int count, int max)
{
    int i;

    if (slot == NULL || slot->fixed != NULL)
        return count;
    if (!(session_on && slot->world != SLOT_COSMETIC))
        for (i = 0; i < local_total; i++)
            count = add_from_paths((const char *const *)local[i].files, local[i].count, sizeof *local[i].files, slot, names,
                                   count, max);
    for (i = 0; i < session_total; i++)
        count = add_from_paths((const char *const *)session[i].entries, session[i].count, sizeof *session[i].entries, slot,
                               names, count, max);
    return count;
}

/* ---- the files of a folder ---- */

static int in_folder(const char *path, const char *folder, size_t folder_length)
{
    return starts_with_no_case(path, folder, folder_length) && path[folder_length] == '/' &&
           strchr(path + folder_length + 1, '/') == NULL;
}

int asset_core_files(const char *folder, AssetFileRef *out, int max)
{
    size_t folder_length = folder != NULL ? strlen(folder) : 0;
    int count = 0, i, k;

    if (folder == NULL || out == NULL || max <= 0)
        return 0;
    if (session_on) {
        for (i = 0; i < session_total; i++)
            for (k = 0; k < session[i].count && count < max; k++) {
                const SessionEntry *entry = &session[i].entries[k];
                AssetFileRef *ref = &out[count];
                int length;

                if (!in_folder(entry->path, folder, folder_length))
                    continue;
                length = snprintf(ref->file, sizeof ref->file, "%s/%s", ASSET_CACHE_ROOT, entry->hash);
                if (length < 0 || (size_t)length >= sizeof ref->file || !fs.exists(fs.context, ref->file))
                    continue;
                snprintf(ref->mod, sizeof ref->mod, "%s", session[i].id);
                snprintf(ref->path, sizeof ref->path, "%s", entry->path);
                count++;
            }
        return count;
    }
    for (i = 0; i < local_total; i++)
        for (k = 0; k < local[i].count && count < max; k++) {
            const IndexEntry *entry = &local[i].files[k];
            AssetFileRef *ref = &out[count];
            int length;

            if (!in_folder(entry->path, folder, folder_length))
                continue;
            length = snprintf(ref->file, sizeof ref->file, "%s/%s/%s", ASSET_MOD_ROOT, local[i].id, entry->path);
            if (length < 0 || (size_t)length >= sizeof ref->file)
                continue;
            snprintf(ref->mod, sizeof ref->mod, "%s", local[i].id);
            snprintf(ref->path, sizeof ref->path, "%s", entry->path);
            count++;
        }
    return count;
}

/* ---- the registries ---- */

int asset_core_session_order(const AssetRegistryMod *mods, int count)
{
    int kind, ok = 1;

    if (!session_on)
        return 0;
    generation++;
    for (kind = 0; kind < ASSET_KIND_COUNT; kind++)
        if (asset_registry_build(&registries[kind], kind, mods, count) < 0)
            ok = 0;
    return ok;
}

const AssetRegistry *asset_core_registry(int kind)
{
    return kind >= 0 && kind < ASSET_KIND_COUNT ? &registries[kind] : NULL;
}

/* The file of a game path in one mod: 1 with the path to read, 0 when the mod has no such file, -1 when "out" is too small. */
static int mod_file_path(const char *mod_id, const char *path, char *out, size_t size)
{
    char file[ASSET_PATH_SIZE];
    int length, i;

    if (session_on) {
        for (i = 0; i < session_total; i++) {
            const SessionEntry *found;

            if (compare_no_case(session[i].id, mod_id) != 0)
                continue;
            found = bsearch(path, session[i].entries, (size_t)session[i].count, sizeof *session[i].entries, compare_paths);
            if (found == NULL)
                return 0;
            length = snprintf(file, sizeof file, "%s/%s", ASSET_CACHE_ROOT, found->hash);
            if (length < 0 || (size_t)length >= sizeof file || !fs.exists(fs.context, file))
                return 0;
            return give(out, size, file) ? 1 : -1;
        }
        return 0;
    }
    for (i = 0; i < local_total; i++) {
        const IndexEntry *found;

        if (compare_no_case(local[i].id, mod_id) != 0)
            continue;
        found = bsearch(path, local[i].files, (size_t)local[i].count, sizeof *local[i].files, compare_paths);
        if (found == NULL)
            return 0;
        /* The path of the table keeps the case of the disk. */
        length = snprintf(file, sizeof file, "%s/%s/%s", ASSET_MOD_ROOT, local[i].id, found->path);
        if (length < 0 || (size_t)length >= sizeof file)
            return 0;
        return give(out, size, file) ? 1 : -1;
    }
    return 0;
}

int asset_core_registry_file(int kind, int number, char *out, size_t size)
{
    const AssetRegistry *registry = asset_core_registry(kind);
    const AssetKindInfo *info = asset_kind_info(kind);
    const AssetRegistryEntry *entry;
    const char *extensions[2];
    char path[ASSET_PATH_SIZE];
    int length, i;

    if (size == 0)
        return -1;
    out[0] = 0;
    entry = registry != NULL ? asset_registry_entry(registry, number) : NULL;
    if (entry == NULL)
        return 0;
    /* The alternative extension (a compressed picture) comes first: when a mod has both files, it is the one to use. */
    extensions[0] = info->alt_extension != NULL ? info->alt_extension : info->extension;
    extensions[1] = info->alt_extension != NULL ? info->extension : NULL;
    for (i = 0; i < 2 && extensions[i] != NULL; i++) {
        int result;

        length = snprintf(path, sizeof path, "%s/%s%s", info->folder, entry->name, extensions[i]);
        if (length < 0 || (size_t)length >= sizeof path)
            return 0;
        result = mod_file_path(entry->mod, path, out, size);
        if (result != 0)
            return result;
    }
    return 0;
}
