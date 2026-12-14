/* The catalog of a host: the mods in a folder, checked, with the hash of each file. */
#include "host_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asset_core.h"
#include "asset_slots.h"
#include "content_file.h"
#include "files.h"
#include "map_check.h"
#include "item_records.h"
#include "media_check.h"
#include "sha256.h"

#ifdef _WIN32
#define host_stricmp _stricmp
#else
#include <strings.h>
#define host_stricmp strcasecmp
#endif

#define INI_SIZE 4096
#define MAX_ENTRIES CONTENT_FOLDER_ENTRIES

/* ---- a list of names that a folder gives ---- */

typedef struct Entry {
    char name[ASSET_NAME_SIZE];
    int is_folder;
} Entry;

typedef struct EntryList {
    Entry *items;
    int count;
    int overflow;
} EntryList;

static void entry_visit(void *user, const char *name, int is_folder)
{
    EntryList *list = user;

    if (list->count >= MAX_ENTRIES) {
        list->overflow = 1;
        return;
    }
    if (strlen(name) >= ASSET_NAME_SIZE) {
        list->overflow = 1;
        return;
    }
    strcpy(list->items[list->count].name, name);
    list->items[list->count].is_folder = is_folder;
    list->count++;
}

static int entry_compare(const void *a, const void *b)
{
    return host_stricmp(((const Entry *)a)->name, ((const Entry *)b)->name);
}

/* Fill a list with the sorted entries of a folder. Return 0 when the memory fails. */
static int entry_list(EntryList *list, const HostFs *fs, const char *folder)
{
    list->count = 0;
    list->overflow = 0;
    list->items = malloc(sizeof(Entry) * MAX_ENTRIES);
    if (list->items == NULL)
        return 0;
    fs->list(fs->context, folder, entry_visit, list);
    qsort(list->items, (size_t)list->count, sizeof(Entry), entry_compare);
    return 1;
}

/* ---- issues ---- */

static void issue(HostCatalog *catalog, const char *format, const char *a, const char *b)
{
    if (catalog->issue_count >= HOST_MAX_ISSUES)
        return;
    snprintf(catalog->issues[catalog->issue_count], HOST_ISSUE_SIZE, format, a, b);
    catalog->issue_count++;
}

/* ---- the content of a file ---- */

/* 1 when the file is a building of version 11, a city of version 7 or a block of version 3, the formats of API 2 (docs/modular.md, S5b). */
static int uses_api_two(const char *path, const unsigned char *data, size_t size)
{
    const AssetSlot *slot = asset_slot_of_path(path);
    uint32_t version;

    if (slot == NULL || size < 4)
        return 0;
    version = (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
    return (host_stricmp(slot->extension, ".sbb") == 0 && version == 11u) ||
           (host_stricmp(slot->extension, ".sbc") == 0 && version == 7u) ||
           (host_stricmp(slot->extension, ".sbl") == 0 && version == 3u);
}

const char *host_content_problem(const char *path, const unsigned char *data, size_t size)
{
    const AssetSlot *slot = asset_slot_of_path(path);

    if (slot == NULL || size == 0)
        return "the file is empty or not in a slot";
    if (host_stricmp(slot->extension, ".png") == 0)
        return media_check_png(data, size);
    if (host_stricmp(slot->extension, ".dds") == 0)
        return media_check_dds(data, size, NULL);
    if (host_stricmp(slot->extension, ".wav") == 0)
        return media_check_wav(data, size);
    if (host_stricmp(slot->extension, ".csm") == 0)
        return media_check_csm(data, size, NULL);
    if (host_stricmp(slot->extension, ".ini") == 0) {
        if (host_stricmp(slot->folder, CONTENT_FOLDER) == 0)
            return content_check((const char *)data, size, NULL, 0);
        return item_records_check((const char *)data, size, NULL, 0);
    }
    if (host_stricmp(slot->extension, ".sbl") == 0)
        return map_check_block(data, size);
    if (host_stricmp(slot->extension, ".sbb") == 0)
        return map_check_building(data, size);
    if (host_stricmp(slot->extension, ".sbc") == 0)
        return map_check_city(data, size);
    return NULL;
}

int host_content_ok(const char *path, const unsigned char *data, size_t size)
{
    static const unsigned char png[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    const AssetSlot *slot = asset_slot_of_path(path);

    if (slot == NULL || size == 0)
        return 0;
    if (host_stricmp(slot->extension, ".png") == 0)
        return size >= sizeof png && memcmp(data, png, sizeof png) == 0;
    if (host_stricmp(slot->extension, ".dds") == 0)
        return size >= 4 && memcmp(data, "DDS ", 4) == 0;
    if (host_stricmp(slot->extension, ".wav") == 0)
        return size >= 12 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WAVE", 4) == 0;
    if (host_stricmp(slot->extension, ".csm") == 0)
        return size >= 4 && memcmp(data, "CSMo", 4) == 0;
    return 1;
}

int host_text_ok(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;

    while (*s != 0) {
        if (*s < 0x20 || *s == 0x7f)
            return 0;
        if (*s < 0x80) {
            s++;
        } else if (*s >= 0xc2 && *s <= 0xdf && (s[1] & 0xc0) == 0x80) {
            s += 2;
        } else if (*s >= 0xe0 && *s <= 0xef && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80 &&
                   !(*s == 0xe0 && s[1] < 0xa0) && !(*s == 0xed && s[1] >= 0xa0)) {
            s += 3;
        } else if (*s >= 0xf0 && *s <= 0xf4 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80 &&
                   (s[3] & 0xc0) == 0x80 && !(*s == 0xf0 && s[1] < 0x90) && !(*s == 0xf4 && s[1] >= 0x90)) {
            s += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

/* ---- one mod ---- */

typedef struct Scan {
    HostCatalog *catalog;
    const HostFs *fs;
    const OfferLimits *limits;
    HostMod *mod;
    char folder_path[OFFER_PATH_SIZE];
    int capacity;
    int world;
    int broken;
    /* 1: check the whole content of each file (host_content_problem), not only its first bytes. */
    int deep;
} Scan;

/* The path of a file of item records: a file with the extension .ini in a folder that is called items. */
static int is_item_file(const char *path)
{
    const size_t length = strlen(path);
    char folder[OFFER_PATH_SIZE];
    const char *slash, *before;

    if (length < 6 || length >= sizeof folder || host_stricmp(path + length - 4, ".ini") != 0)
        return 0;
    slash = strrchr(path, '/');
    if (slash == NULL)
        return 0;
    memcpy(folder, path, (size_t)(slash - path));
    folder[slash - path] = 0;
    before = strrchr(folder, '/');
    return host_stricmp(before != NULL ? before + 1 : folder, "items") == 0 ||
           host_stricmp(before != NULL ? before + 1 : folder, CONTENT_FOLDER) == 0;
}

/* Cut the server group out of the bytes of a file of item records. The memory of "data" is freed and the new bytes are
 * returned, or NULL when the memory fails. */
static unsigned char *shared_item_bytes(unsigned char *data, size_t *size)
{
    unsigned char *out = (unsigned char *)malloc(*size + 1);
    int length;

    if (out == NULL) {
        free(data);
        return NULL;
    }
    length = item_records_shared_text((const char *)data, *size, (char *)out, *size + 1);
    free(data);
    if (length < 0) {
        free(out);
        return NULL;
    }
    *size = (size_t)length;
    return out;
}

unsigned char *host_read_for_client(const HostFs *fs, const char *path, size_t max, size_t *size)
{
    unsigned char *data = fs->read_file(fs->context, path, max, size);

    if (data != NULL && is_item_file(path))
        data = shared_item_bytes(data, size);
    return data;
}

static int file_add(Scan *scan, const char *relative, const char *full)
{
    HostMod *mod = scan->mod;
    HostFile *file;
    unsigned char *data;
    size_t size;
    char hash[65];

    if (!asset_path_is_slot(relative)) {
        issue(scan->catalog, "mod %s: the file %s is not in a slot and is ignored", mod->folder, relative);
        return 1;
    }
    if (strlen(relative) >= OFFER_PATH_SIZE) {
        issue(scan->catalog, "mod %s: the path %s is too long", mod->folder, relative);
        return 0;
    }
    if (mod->file_count >= OFFER_MAX_FILES) {
        issue(scan->catalog, "mod %s: more files than the offer allows (at %s)", mod->folder, relative);
        return 0;
    }
    data = scan->fs->read_file(scan->fs->context, full, scan->limits->file, &size);
    if (data == NULL) {
        issue(scan->catalog, "mod %s: the file %s is missing or above the file limit", mod->folder, relative);
        return 0;
    }
    if (!host_content_ok(relative, data, size)) {
        free(data);
        issue(scan->catalog, "mod %s: the file %s has not the type of its slot", mod->folder, relative);
        return 0;
    }
    /* A file with chunks is read only by API 2. The mod must say so, or an older client would take the file for a broken one. */
    if (uses_api_two(relative, data, size) && mod->min_api < 2) {
        free(data);
        issue(scan->catalog, "mod %s: the file %s has chunks (building version 11, city version 7 or block version 3), so mod.ini needs min_api=2", mod->folder, relative);
        return 0;
    }
    if (scan->deep) {
        const char *problem = host_content_problem(relative, data, size);

        if (problem != NULL) {
            char text[HOST_ISSUE_SIZE];

            free(data);
            snprintf(text, sizeof text, "mod %s: the file %s is refused (%s)", mod->folder, relative, problem);
            issue(scan->catalog, "%s", text, "");
            return 0;
        }
    }
    if (is_item_file(relative)) {
        data = shared_item_bytes(data, &size);
        if (data == NULL) {
            issue(scan->catalog, "mod %s: the file %s ran out of memory", mod->folder, relative);
            return 0;
        }
    }
    sha256_buffer(data, size, hash);
    free(data);
    if (mod->bytes + size > scan->limits->mod || scan->catalog->bytes + mod->bytes + size > scan->limits->total) {
        issue(scan->catalog, "mod %s: the size of %s is above the limit of a mod or of the offer", mod->folder, relative);
        return 0;
    }
    if (mod->file_count >= scan->capacity) {
        int capacity = scan->capacity == 0 ? 16 : scan->capacity * 2;
        HostFile *grown = realloc(mod->files, sizeof(HostFile) * (size_t)capacity);

        if (grown == NULL)
            return 0;
        mod->files = grown;
        scan->capacity = capacity;
    }
    file = &mod->files[mod->file_count++];
    /* The memory from realloc is not empty: the address list must start at zero. */
    memset(file, 0, sizeof *file);
    strcpy(file->path, relative);
    strcpy(file->sha256, hash);
    file->size = (uint32_t)size;
    mod->bytes += size;
    if (asset_path_is_world_slot(relative))
        scan->world = 1;
    return 1;
}

static int file_path_compare(const void *a, const void *b)
{
    return host_stricmp((*(const HostFile *const *)a)->path, (*(const HostFile *const *)b)->path);
}

/* Walk a folder of the mod. "relative" is the path inside the mod ("" for the mod folder). */
static int walk(Scan *scan, const char *relative, int depth)
{
    EntryList list;
    int i, ok = 1;
    char folder[OFFER_PATH_SIZE];

    if (snprintf(folder, sizeof folder, "%s%s%s", scan->folder_path, relative[0] != 0 ? "/" : "", relative) >=
        (int)sizeof folder)
        return 0;
    if (!entry_list(&list, scan->fs, folder))
        return 0;
    if (list.overflow) {
        issue(scan->catalog, "mod %s: a folder has too many entries or a name that is too long", scan->mod->folder, "");
        ok = 0;
    }
    for (i = 0; ok && i < list.count; i++) {
        char child[OFFER_PATH_SIZE], full[OFFER_PATH_SIZE];

        if (snprintf(child, sizeof child, "%s%s%s", relative, relative[0] != 0 ? "/" : "", list.items[i].name) >=
                (int)sizeof child ||
            snprintf(full, sizeof full, "%s/%s", scan->folder_path, child) >= (int)sizeof full) {
            ok = 0;
            break;
        }
        if (list.items[i].is_folder) {
            if (depth + 1 >= HOST_MAX_DEPTH) {
                issue(scan->catalog, "mod %s: the folder %s is too deep and is ignored", scan->mod->folder, child);
                continue;
            }
            ok = walk(scan, child, depth + 1);
        } else if (relative[0] == 0 &&
                   (host_stricmp(list.items[i].name, "mod.ini") == 0 || host_stricmp(list.items[i].name, "files.txt") == 0 ||
                    host_stricmp(list.items[i].name, "urls.txt") == 0)) {
            continue;
        } else {
            ok = file_add(scan, child, full);
        }
    }
    free(list.items);
    return ok;
}

#define URLS_FILE_MAX 65536

/* Add one address to a file of the mod. "source" names where the address came from, for the issues.
 * An address that names no file, breaks the rules, or is the fifth of a file is left out with an issue. */
static void append_url(HostCatalog *catalog, HostMod *mod, const char *path, const char *address, const char *source)
{
    HostFile *file = NULL;
    char who[160];
    size_t length;
    int i;

    /* issue() takes two text arguments, so the mod and the source go into one. */
    snprintf(who, sizeof who, "%s: %s", mod->folder, source);
    for (i = 0; i < mod->file_count; i++)
        if (strcmp(mod->files[i].path, path) == 0)
            file = &mod->files[i];
    if (file == NULL) {
        issue(catalog, "mod %s names the file %s, which the mod does not have", who, path);
        return;
    }
    if (!offer_url_ok(address)) {
        issue(catalog, "mod %s has an address that the rules refuse for %s", who, path);
        return;
    }
    /* A client downloads only from GitHub, so an address on another website is left out (the host gives the file). */
    if (!offer_url_github(address)) {
        issue(catalog, "mod %s has an address for %s that is not on GitHub: it is left out", who, path);
        return;
    }
    if (file->url_count >= OFFER_MAX_URLS) {
        issue(catalog, "mod %s has more than 4 addresses for %s", who, path);
        return;
    }
    length = strlen(address);
    file->urls[file->url_count] = malloc(length + 1);
    if (file->urls[file->url_count] != NULL) {
        memcpy(file->urls[file->url_count], address, length + 1);
        file->url_count++;
    }
}

/* Read urls.txt: each line is the path of a file of the mod, a space and an address. A line that does not fit
 * a file, or breaks the rules of an address, or is the fifth address of a file, is left out with an issue. */
static void read_urls(HostCatalog *catalog, const HostFs *fs, HostMod *mod)
{
    char path[OFFER_PATH_SIZE];
    unsigned char *data;
    size_t size = 0, at = 0;

    snprintf(path, sizeof path, "%s/%s/urls.txt", catalog->root, mod->folder);
    data = fs->read_file(fs->context, path, URLS_FILE_MAX, &size);
    if (data == NULL)
        return;
    while (at < size) {
        size_t end = at, length, split;
        char line[OFFER_PATH_SIZE + OFFER_MAX_URL + 2];

        while (end < size && data[end] != '\n')
            end++;
        length = end - at;
        if (length > 0 && data[at + length - 1] == '\r')
            length--;
        if (length > 0 && length < sizeof line) {
            memcpy(line, data + at, length);
            line[length] = 0;
            for (split = 0; line[split] != 0 && line[split] != ' '; split++)
                ;
            if (line[split] == ' ') {
                line[split] = 0;
                append_url(catalog, mod, line, line + split + 1, "urls.txt");
            } else {
                issue(catalog, "mod %s: a line of urls.txt has no address", mod->folder, "");
            }
        }
        at = end + 1;
    }
    free(data);
}

/* The override of a mod id, or NULL. */
static const HostModOverride *find_override(const HostModOverride *overrides, int count, const char *id)
{
    int i;

    if (overrides == NULL || count <= 0)
        return NULL;
    for (i = 0; i < count; i++)
        if (overrides[i].id != NULL && host_stricmp(overrides[i].id, id) == 0)
            return &overrides[i];
    return NULL;
}

/* The extra addresses of the override of a mod. Each line is "path url", as urls.txt. */
static void apply_url_override(HostCatalog *catalog, HostMod *mod, const HostModOverride *overrides, int count)
{
    const HostModOverride *override = find_override(overrides, count, mod->id);
    int i;

    if (override == NULL || override->urls == NULL)
        return;
    for (i = 0; i < override->url_count; i++) {
        const char *line = override->urls[i];
        char path[OFFER_PATH_SIZE];
        size_t split = 0;

        if (line == NULL)
            continue;
        while (line[split] != 0 && line[split] != ' ')
            split++;
        if (line[split] != ' ' || split == 0 || split >= sizeof path)
            continue;
        memcpy(path, line, split);
        path[split] = 0;
        append_url(catalog, mod, path, line + split + 1, "an override");
    }
}

/* Read the manifest and the files of one folder. Return 1 when the mod joins the catalog. */
static int mod_add(HostCatalog *catalog, const HostFs *fs, const OfferLimits *limits, const char *folder_name, int deep,
                   const HostModOverride *overrides, int override_count)
{
    Scan scan;
    HostMod *mod = &catalog->mods[catalog->mod_count];
    ModManifest manifest;
    unsigned char *ini;
    size_t ini_size;
    char path[OFFER_PATH_SIZE], text[INI_SIZE];
    EntryList root;
    int i, has_scripts = 0;

    memset(mod, 0, sizeof *mod);
    if (!sr_name_ok(folder_name)) {
        issue(catalog, "the folder %s has a name that is not allowed", folder_name, "");
        return 0;
    }
    snprintf(path, sizeof path, "%s/%s/mod.ini", catalog->root, folder_name);
    ini = fs->read_file(fs->context, path, INI_SIZE - 1, &ini_size);
    if (ini == NULL) {
        issue(catalog, "the folder %s has no mod.ini (or it is too big)", folder_name, "");
        return 0;
    }
    memcpy(text, ini, ini_size);
    text[ini_size] = 0;
    free(ini);
    if (!mod_manifest_parse(text, &manifest) || strcmp(manifest.id, folder_name) != 0 || manifest.min_api < 1) {
        issue(catalog, "mod %s: the manifest is wrong (id, name, version or min_api)", folder_name, "");
        return 0;
    }
    if (manifest.min_api > ASSET_API) {
        issue(catalog, "mod %s: needs a newer API than this host", folder_name, "");
        return 0;
    }
    if (!host_text_ok(manifest.name) || !host_text_ok(manifest.version) || manifest.name[0] == 0 || manifest.version[0] == 0) {
        issue(catalog, "mod %s: the name or the version is empty or not plain UTF-8", folder_name, "");
        return 0;
    }
    snprintf(path, sizeof path, "%s/%s", catalog->root, folder_name);
    if (!entry_list(&root, fs, path))
        return 0;
    for (i = 0; i < root.count; i++)
        if (root.items[i].is_folder && host_stricmp(root.items[i].name, "scripts") == 0)
            has_scripts = 1;
    free(root.items);
    if (has_scripts) {
        issue(catalog, "mod %s: has a scripts folder, which API 1 does not accept", folder_name, "");
        return 0;
    }

    memset(&scan, 0, sizeof scan);
    scan.catalog = catalog;
    scan.fs = fs;
    scan.limits = limits;
    scan.deep = deep;
    scan.mod = mod;
    snprintf(scan.folder_path, sizeof scan.folder_path, "%s/%s", catalog->root, folder_name);
    snprintf(mod->folder, sizeof mod->folder, "%s", folder_name);
    snprintf(mod->id, sizeof mod->id, "%s", manifest.id);
    snprintf(mod->name, sizeof mod->name, "%s", manifest.name);
    snprintf(mod->version, sizeof mod->version, "%s", manifest.version);
    mod->required = manifest.has_required ? manifest.required : 0;
    mod->min_api = manifest.min_api;
    if (!walk(&scan, "", 0)) {
        free(mod->files);
        memset(mod, 0, sizeof *mod);
        return 0;
    }
    {
        /* Sorted, a twin of a path is next to it. A pair loop costs the square of the file count. */
        const HostFile **sorted = malloc((size_t)(mod->file_count > 0 ? mod->file_count : 1) * sizeof *sorted);

        if (sorted == NULL) {
            free(mod->files);
            memset(mod, 0, sizeof *mod);
            return 0;
        }
        for (i = 0; i < mod->file_count; i++)
            sorted[i] = &mod->files[i];
        qsort(sorted, (size_t)mod->file_count, sizeof *sorted, file_path_compare);
        for (i = 1; i < mod->file_count; i++)
            if (host_stricmp(sorted[i - 1]->path, sorted[i]->path) == 0) {
                issue(catalog, "mod %s: the path %s is twice (the names differ only in case)", folder_name,
                      sorted[i]->path);
                free(sorted);
                free(mod->files);
                memset(mod, 0, sizeof *mod);
                return 0;
            }
        free(sorted);
    }
    mod->sim = scan.world;
    if (mod->file_count == 0) {
        issue(catalog, "mod %s: has no file in a slot", folder_name, "");
        free(mod->files);
        memset(mod, 0, sizeof *mod);
        return 0;
    }
    /* The owner of the server decides the final required mark. */
    {
        const HostModOverride *override = find_override(overrides, override_count, mod->id);

        if (override != NULL && override->required >= 0)
            mod->required = override->required;
    }
    if (mod->sim && !mod->required) {
        issue(catalog, "mod %s: has a world file and needs required=1", folder_name, "");
        free(mod->files);
        memset(mod, 0, sizeof *mod);
        return 0;
    }
    read_urls(catalog, fs, mod);
    apply_url_override(catalog, mod, overrides, override_count);
    catalog->bytes += mod->bytes;
    catalog->mod_count++;
    return 1;
}

int host_catalog_scan(HostCatalog *catalog, const HostFs *fs, const char *root, const OfferLimits *limits,
                      const HostModOverride *overrides, int override_count)
{
    return host_catalog_scan_deep(catalog, fs, root, limits, 0, overrides, override_count);
}

int host_catalog_scan_deep(HostCatalog *catalog, const HostFs *fs, const char *root, const OfferLimits *limits, int deep,
                           const HostModOverride *overrides, int override_count)
{
    EntryList list;
    int i;

    memset(catalog, 0, sizeof *catalog);
    if (strlen(root) >= sizeof catalog->root)
        return 0;
    strcpy(catalog->root, root);
    if (!entry_list(&list, fs, root))
        return 0;
    if (list.overflow)
        issue(catalog, "the mod folder has too many entries or a name that is too long", "", "");
    for (i = 0; i < list.count; i++) {
        if (!list.items[i].is_folder)
            continue;
        if (catalog->mod_count >= OFFER_MAX_MODS) {
            issue(catalog, "mod %s: more mods than the offer allows, left out", list.items[i].name, "");
            continue;
        }
        mod_add(catalog, fs, limits, list.items[i].name, deep, overrides, override_count);
    }
    free(list.items);
    /* An override that names no mod is a mistake of the config. */
    if (overrides != NULL)
        for (i = 0; i < override_count; i++) {
            int m, found = 0;

            if (overrides[i].id == NULL)
                continue;
            for (m = 0; m < catalog->mod_count; m++)
                if (host_stricmp(catalog->mods[m].id, overrides[i].id) == 0)
                    found = 1;
            if (!found)
                issue(catalog, "an override names the mod %s, which is not in the catalog", overrides[i].id, "");
        }
    return catalog->mod_count;
}

void host_catalog_world_hash(const HostCatalog *catalog, char out[65])
{
    Sha256 hash;
    uint8_t digest[32];
    int i, j;

    sha256_start(&hash);
    for (i = 0; i < catalog->mod_count; i++) {
        const HostMod *mod = &catalog->mods[i];

        for (j = 0; j < mod->file_count; j++)
            if (asset_path_is_world_slot(mod->files[j].path)) {
                sha256_add(&hash, mod->files[j].path, strlen(mod->files[j].path) + 1);
                sha256_add(&hash, mod->files[j].sha256, 65);
            }
    }
    sha256_finish(&hash, digest);
    sha256_hex(digest, out);
}

void host_catalog_free(HostCatalog *catalog)
{
    int i;

    for (i = 0; i < catalog->mod_count; i++) {
        int f, u;

        for (f = 0; f < catalog->mods[i].file_count; f++)
            for (u = 0; u < catalog->mods[i].files[f].url_count; u++)
                free(catalog->mods[i].files[f].urls[u]);
        free(catalog->mods[i].files);
    }
    memset(catalog, 0, sizeof *catalog);
}

const HostFile *host_catalog_find(const HostCatalog *catalog, const char *sha256, const HostMod **mod)
{
    int m, f;

    for (m = 0; m < catalog->mod_count; m++)
        for (f = 0; f < catalog->mods[m].file_count; f++)
            if (strcmp(catalog->mods[m].files[f].sha256, sha256) == 0) {
                if (mod != NULL)
                    *mod = &catalog->mods[m];
                return &catalog->mods[m].files[f];
            }
    return NULL;
}
