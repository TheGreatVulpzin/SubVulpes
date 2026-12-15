/* The catalog of the new vehicle types of the active mods (slice S4 of docs/modular.md).
 *
 * It works like the item catalog: the server and the client build it from the same files in the same order, so a record gets
 * the same object type number on both sides: CONTENT_OBJECT_TYPES_BASE plus its place in the catalog. Only the files of
 * content/ hold vehicles. The code has no dependency on the game.
 */
#ifndef SR_VEHICLE_CATALOG_H
#define SR_VEHICLE_CATALOG_H

#include "item_catalog.h"
#include "../overrosa/common/vehicle_records.h"

typedef struct VehicleCatalogEntry {
    char mod[VEHICLE_RECORD_NAME_SIZE];
    VehicleRecord record;
} VehicleCatalogEntry;

#define VEHICLE_CATALOG_ISSUES 8

typedef struct VehicleCatalog {
    int count;
    /* 1 when the catalog refused every record because there were more than it holds. */
    int full;
    int issue_count;
    char issues[VEHICLE_CATALOG_ISSUES][160];
    VehicleCatalogEntry entries[CONTENT_NEW_VEHICLE_TYPES];
} VehicleCatalog;

/* Drop the entries and read the sources in order. A source that is not a file of content/ is skipped. A bad record or a name
 * that comes twice in a mod is an issue and takes no place. More good records than the catalog holds refuse all of them.
 * "client" is 1 for a client: the server group stays zero. Return the number of entries. */
int vehicle_catalog_build(VehicleCatalog *catalog, const ItemSource *sources, int count, ItemReadFn read, void *context,
                          int client);

/* The object type number of "<mod>:<name>" (no case), or -1. */
int vehicle_catalog_find(const VehicleCatalog *catalog, const char *mod, const char *name);

#endif /* SR_VEHICLE_CATALOG_H */
