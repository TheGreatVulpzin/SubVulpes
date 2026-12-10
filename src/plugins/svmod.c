/* Unpack a .svmod into overrosa/mods/<id>. See docs/svmod.md.
 *
 * The reader trusts nothing: it checks the magic, the version, the count, the names, the sizes, the
 * hashes and the mod id before it writes a single file. It writes to a staging folder and renames it,
 * so a half-written mod never appears in overrosa/mods.
 */
#include "plugin_internal.h"
#include "svmod.h"

#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "bcrypt.lib")

#define SVMD_MAGIC 0x444d5653u /* "SVMD" in little-endian bytes */
#define SVMD_VERSION 1
#define SVMD_MAX_ENTRIES 4096u
#define SVMD_MAX_NAME 512u
#define SVMD_MAX_FILE (16u * 1024u * 1024u)
#define SVMD_MAX_TOTAL (256u * 1024u * 1024u)
#define SVMD_MODS "overrosa\\mods"
#define SVMD_STAGING SVMD_MODS "\\svmod-staging"

typedef struct {
    const unsigned char *name;
    unsigned name_len;
    unsigned size;
    const unsigned char *sha;
    const unsigned char *data;
} Entry;

static unsigned read_u32(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static int sha256_buffer(const unsigned char *data, size_t size, unsigned char out[32])
{
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    int ok = 0;

    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0 ||
        BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0) < 0)
        goto done;
    if (BCryptHashData(hash, (PUCHAR)data, (ULONG)size, 0) < 0 || BCryptFinishHash(hash, out, 32, 0) < 0)
        goto done;
    ok = 1;
done:
    if (hash)
        BCryptDestroyHash(hash);
    if (algorithm)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    return ok;
}

/* A Windows device name ("CON", "NUL", "COM1" and so on), alone or before the first dot. Windows opens the
 * device and not a file for such a name. */
static int device_name(const unsigned char *part, size_t len)
{
    static const char *const names[] = {"CON", "PRN", "AUX", "NUL"};
    size_t stem = 0, i;
    char upper[8];

    while (stem < len && part[stem] != '.')
        stem++;
    if (stem != 3 && stem != 4)
        return 0;
    for (i = 0; i < stem; i++)
        upper[i] = (part[i] >= 'a' && part[i] <= 'z') ? (char)(part[i] - 'a' + 'A') : (char)part[i];
    upper[stem] = 0;
    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (stem == 3 && strcmp(upper, names[i]) == 0)
            return 1;
    return stem == 4 && (memcmp(upper, "COM", 3) == 0 || memcmp(upper, "LPT", 3) == 0) && upper[3] >= '1' &&
           upper[3] <= '9';
}

/* One part of a path: 1 to 64 bytes, starts with a letter or digit, then letters, digits, dot,
 * underscore, hyphen and space. It does not end in a dot or a space (Windows drops them, so two names
 * could meet in one file) and it is not a device name. */
static int part_ok(const unsigned char *part, size_t len)
{
    size_t i;
    unsigned char first;

    if (len == 0 || len > 64)
        return 0;
    first = part[0];
    if (!((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') || (first >= '0' && first <= '9')))
        return 0;
    for (i = 1; i < len; i++) {
        unsigned char c = part[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
              c == '_' || c == '-' || c == ' '))
            return 0;
    }
    if (part[len - 1] == '.' || part[len - 1] == ' ')
        return 0;
    return !device_name(part, len);
}

/* A relative path with forward slashes. No NUL, backslash, drive letter, empty part, dot part or
 * dot-dot part. */
static int name_ok(const unsigned char *name, size_t len)
{
    size_t i, part_start = 0;

    if (len == 0 || len > SVMD_MAX_NAME || name[0] == '/' || name[len - 1] == '/')
        return 0;
    for (i = 0; i < len; i++)
        if (name[i] == 0 || name[i] == '\\' || name[i] == ':')
            return 0;
    for (i = 0; i <= len; i++) {
        if (i == len || name[i] == '/') {
            size_t plen = i - part_start;
            const unsigned char *part = name + part_start;
            if (!part_ok(part, plen) || (plen == 2 && part[0] == '.' && part[1] == '.'))
                return 0;
            part_start = i + 1;
        }
    }
    return 1;
}

/* The mod id from the text of mod.ini: the value of the id= line. */
static void mod_id(const unsigned char *text, unsigned size, char out[SV_PLUGIN_ID_SIZE])
{
    unsigned i;

    out[0] = 0;
    for (i = 0; i + 3 < size; i++) {
        unsigned j, start;
        if (i != 0 && text[i - 1] != '\n' && text[i - 1] != '\r')
            continue;
        if (text[i] != 'i' || text[i + 1] != 'd' || text[i + 2] != '=')
            continue;
        start = i + 3;
        for (j = start; j < size && text[j] != '\r' && text[j] != '\n' && j - start < SV_PLUGIN_ID_SIZE - 1; j++)
            ;
        if (j > start && j - start < SV_PLUGIN_ID_SIZE) {
            memcpy(out, text + start, j - start);
            out[j - start] = 0;
            return;
        }
    }
}

/* Write one entry under root. The name uses forward slashes; the path turns them into backslashes.
 * The name already passed name_ok, so no part is empty, "..", a drive letter or a backslash. */
static int write_entry(const char *root, const Entry *entry)
{
    char path[MAX_PATH];
    FILE *file;
    unsigned i;
    size_t root_len = strlen(root), len;

    if (root_len + 1 + entry->name_len >= sizeof path)
        return 0;
    memcpy(path, root, root_len);
    path[root_len] = '\\';
    len = root_len + 1;
    for (i = 0; i < entry->name_len; i++) {
        unsigned char c = entry->name[i];
        path[len++] = (c == '/') ? '\\' : (char)c;
    }
    path[len] = 0;

    /* Make each folder: cut at each backslash after the root and create the prefix. The root itself
     * already exists. */
    for (i = (unsigned)root_len + 1; i < len; i++) {
        if (path[i] == '\\') {
            path[i] = 0;
            if (!CreateDirectoryA(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
                return 0;
            path[i] = '\\';
        }
    }

    file = fopen(path, "wb");
    if (file == NULL)
        return 0;
    if (entry->size > 0 && fwrite(entry->data, 1, entry->size, file) != entry->size) {
        fclose(file);
        return 0;
    }
    fclose(file);
    return 1;
}

/* Delete a folder tree that this reader wrote: plain files, at most a few levels deep. A link (a junction
 * or a symbolic link) is removed itself and never followed, so a link that someone planted at the staging
 * path cannot make this delete the files of another folder. */
static void remove_tree(const char *path)
{
    DWORD attributes = GetFileAttributesA(path);
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        if (!RemoveDirectoryA(path))
            DeleteFileA(path);
    } else if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        char pattern[MAX_PATH];
        WIN32_FIND_DATAA found;
        HANDLE search;
        int length = snprintf(pattern, sizeof pattern, "%s\\*", path);
        if (length < 0 || (size_t)length >= sizeof pattern)
            return;
        search = FindFirstFileA(pattern, &found);
        if (search != INVALID_HANDLE_VALUE) {
            do {
                char child[MAX_PATH];
                if (!strcmp(found.cFileName, ".") || !strcmp(found.cFileName, ".."))
                    continue;
                length = snprintf(child, sizeof child, "%s\\%s", path, found.cFileName);
                if (length < 0 || (size_t)length >= sizeof child)
                    continue;
                if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    remove_tree(child);
                else
                    DeleteFileA(child);
            } while (FindNextFileA(search, &found));
            FindClose(search);
        }
        RemoveDirectoryA(path);
    } else {
        DeleteFileA(path);
    }
}

int sv_mod_unpack(const char *path)
{
    Entry *entries = NULL;
    unsigned char *data = NULL;
    unsigned char digest[32];
    const unsigned char *p;
    unsigned magic, version, count, reserved, total = 0;
    long size;
    unsigned i;
    FILE *file = NULL;
    int bad = 0;
    int ini_index = -1;
    char id[SV_PLUGIN_ID_SIZE] = "";
    char target[MAX_PATH];

    file = fopen(path, "rb");
    if (file == NULL) {
        sv_error("[svmod] Can't open %s", path);
        return 1;
    }
    if (fseek(file, 0, SEEK_END) != 0)
        bad = 1;
    size = ftell(file);
    if (size < 16 || size > (long)(SVMD_MAX_TOTAL + 4u * 1024u * 1024u))
        bad = 1;
    if (!bad) {
        data = malloc((size_t)size);
        if (data == NULL)
            bad = 1;
        else if (fseek(file, 0, SEEK_SET) != 0 || fread(data, 1, (size_t)size, file) != (size_t)size)
            bad = 1;
    }
    fclose(file);
    if (bad) {
        sv_error("[svmod] Can't read %s. It is too small or too big", path);
        free(data);
        return 1;
    }

    magic = read_u32(data);
    version = read_u32(data + 4);
    count = read_u32(data + 8);
    reserved = read_u32(data + 12);
    if (magic != SVMD_MAGIC || version != SVMD_VERSION || reserved != 0 || count < 1 || count > SVMD_MAX_ENTRIES) {
        sv_error("[svmod] Can't use %s. It has a bad header", path);
        free(data);
        return 1;
    }

    entries = malloc((size_t)count * sizeof *entries);
    if (entries == NULL) {
        free(data);
        return 1;
    }

    /* Pass 1: the table. Check names, sizes, the sum and duplicates. */
    p = data + 16;
    for (i = 0; i < count && !bad; i++) {
        unsigned name_len, fsize, j;

        if (p + 8 > data + size) {
            bad = 1;
            break;
        }
        name_len = read_u32(p);
        p += 4;
        if (name_len < 1 || name_len > SVMD_MAX_NAME || p + name_len + 4 + 32 > data + size ||
            !name_ok(p, name_len)) {
            sv_error("[svmod] Can't use %s. It has a bad name in the table", path);
            bad = 1;
            break;
        }
        for (j = 0; j < i; j++)
            /* The case does not count: NTFS gives one file to "Mod.ini" and "mod.ini". */
            if (entries[j].name_len == name_len && _memicmp(entries[j].name, p, name_len) == 0) {
                sv_error("[svmod] Can't use %s. It has the same name twice", path);
                bad = 1;
                break;
            }
        entries[i].name = p;
        entries[i].name_len = name_len;
        if (name_len == 7 && memcmp(p, "mod.ini", 7) == 0)
            ini_index = (int)i;
        p += name_len;
        fsize = read_u32(p);
        p += 4;
        if (fsize > SVMD_MAX_FILE) {
            sv_error("[svmod] Can't use %s. It has a file above 16 MiB", path);
            bad = 1;
            break;
        }
        total += fsize;
        if (total > SVMD_MAX_TOTAL) {
            sv_error("[svmod] Can't use %s. It is above 256 MiB", path);
            bad = 1;
            break;
        }
        entries[i].size = fsize;
        entries[i].sha = p;
        p += 32;
    }
    if (!bad && p != data + size - total) {
        sv_error("[svmod] Can't use %s. It has bytes after the data section, or it is short", path);
        bad = 1;
    }
    if (!bad && ini_index < 0) {
        sv_error("[svmod] Can't use %s. It has no mod.ini", path);
        bad = 1;
    }
    if (bad) {
        free(entries);
        free(data);
        return 1;
    }

    /* The data of each entry follows the table in the same order. */
    {
        const unsigned char *body = data + (size - total);
        for (i = 0; i < count; i++) {
            entries[i].data = body;
            body += entries[i].size;
        }
    }

    /* Pass 2: hash each file and verify it. */
    for (i = 0; i < count && !bad; i++) {
        if (!sha256_buffer(entries[i].data, entries[i].size, digest) || memcmp(digest, entries[i].sha, 32) != 0) {
            sv_error("[svmod] Can't use %s. A file hash does not match", path);
            bad = 1;
        }
    }
    if (bad) {
        free(entries);
        free(data);
        return 1;
    }

    mod_id(entries[ini_index].data, entries[ini_index].size, id);
    if (!sv_plugin_id(id)) {
        sv_error("[svmod] Can't use %s. It has a bad mod id", path);
        free(entries);
        free(data);
        return 1;
    }

    /* Unpack to a staging folder, then rename. */
    remove_tree(SVMD_STAGING);
    if ((!CreateDirectoryA("overrosa", NULL) && GetLastError() != ERROR_ALREADY_EXISTS) ||
        (!CreateDirectoryA(SVMD_MODS, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)) {
        sv_error("[svmod] Can't make " SVMD_MODS);
        free(entries);
        free(data);
        return 1;
    }
    if (!CreateDirectoryA(SVMD_STAGING, NULL)) {
        sv_error("[svmod] Can't make the staging folder");
        free(entries);
        free(data);
        return 1;
    }
    for (i = 0; i < count && !bad; i++)
        if (!write_entry(SVMD_STAGING, &entries[i])) {
            sv_error("[svmod] Can't write %.*s of %s", (int)entries[i].name_len, (const char *)entries[i].name, path);
            bad = 1;
        }
    if (!bad) {
        int length = snprintf(target, sizeof target, SVMD_MODS "\\%s", id);
        if (length < 0 || (size_t)length >= sizeof target) {
            bad = 1;
        } else if (GetFileAttributesA(target) != INVALID_FILE_ATTRIBUTES) {
            sv_warn("[svmod] overrosa\\mods\\%s already exists. It is not replaced", id);
            bad = 1;
        } else if (!MoveFileA(SVMD_STAGING, target)) {
            sv_error("[svmod] Can't move the staging folder into overrosa\\mods");
            bad = 1;
        }
    }
    if (bad)
        remove_tree(SVMD_STAGING);
    free(entries);
    free(data);
    if (!bad)
        sv_log("MOD\t%s\t%u entries unpacked", id, count);
    return bad ? 1 : 0;
}
