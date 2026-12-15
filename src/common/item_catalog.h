/* The catalog of the new item types of the active mods (slice S3 of docs/modular.md).
 *
 * The server and the client both build it from the same files in the same order, so a record gets the same item type number on
 * both sides: CONTENT_ITEM_TYPES_BASE plus its place in the catalog. The code has no dependency on the game. The caller lists the files
 * (mod by mod, in the order of the offer, the files of a mod by name) and gives a function that reads a file.
 */
#ifndef SR_ITEM_CATALOG_H
#define SR_ITEM_CATALOG_H

#include <stddef.h>

#include "../overrosa/common/content_file.h"
#include "../overrosa/common/item_records.h"

#define ITEM_SOURCE_PATH_SIZE 192

typedef struct ItemSource {
    char mod[ITEM_RECORD_NAME_SIZE];
    char file[ITEM_SOURCE_PATH_SIZE]; /* where the bytes are: a path for the reader function */
    /* 1 for a file of content/: the sections have a type, and the catalog takes the ones of its own type. */
    int content;
} ItemSource;

/* Read a file into "buffer" (at most "size" bytes). Return the length, or -1 when it cannot be read. */
typedef int (*ItemReadFn)(void *context, const char *file, char *buffer, size_t size);

typedef struct ItemCatalogEntry {
    char mod[ITEM_RECORD_NAME_SIZE];
    ItemRecord record;
} ItemCatalogEntry;

#define ITEM_CATALOG_ISSUES 8

typedef struct ItemCatalog {
    int count;
    /* 1 when the catalog refused every record because there were more than it holds. */
    int full;
    int issue_count;
    char issues[ITEM_CATALOG_ISSUES][160];
    ItemCatalogEntry entries[CONTENT_NEW_ITEM_TYPES];
} ItemCatalog;

/* Drop the entries and read the sources in order. A bad record or a name that comes twice in a mod is an issue and takes no
 * place. When more records are good than the catalog holds, it refuses all of them (as the registries of S1 do), so both sides see the
 * same. "client" is 1 for a client: the server group stays zero. Return the number of entries. */
int item_catalog_build(ItemCatalog *catalog, const ItemSource *sources, int count, ItemReadFn read, void *context, int client);

/* The item type number of "<mod>:<name>" (no case), or -1. */
int item_catalog_find(const ItemCatalog *catalog, const char *mod, const char *name);

#endif /* SR_ITEM_CATALOG_H */
