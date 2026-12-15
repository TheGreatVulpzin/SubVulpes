/* The vehicle types that the mods add: the records of content/*.ini with type=vehicle go into the object type table, from
 * CONTENT_OBJECT_TYPES_BASE.
 *
 * The server and the client read the same files in the same order, so the same number names the same type on both sides
 * (vehicle_catalog.h). The base types never change.
 */
#include "vehicle_mods.h"

#include <stdio.h>
#include <string.h>

#include "asset_core.h"
#include "object_types.h"
#include "sr_runtime.h"

#define SOURCES_PER_FOLDER (ASSET_MAX_MODS * 64)

static VehicleCatalog catalog;
static int applied;
/* The model and the texture of a record by registry number, or -1. */
static struct {
    int model, texture, wheel_model, wheel_texture;
} visual[CONTENT_NEW_VEHICLE_TYPES];
/* The types that the bots of the traffic may drive. */
static int traffic[CONTENT_NEW_VEHICLE_TYPES], traffic_count;

static int registry_number(int kind, const char *mod, const char *name)
{
    const AssetRegistry *registry = asset_core_registry(kind);

    return name[0] != 0 && registry != NULL ? asset_registry_find(registry, mod, name) : -1;
}

static int read_file(void *context, const char *file, char *buffer, size_t size)
{
    FILE *f = fopen(file, "rb");
    size_t n;

    (void)context;
    if (f == NULL)
        return -1;
    n = fread(buffer, 1, size + 1, f);
    fclose(f);
    return n > size ? -1 : (int)n;
}

static int add_folder(const char *folder, int content, ItemSource *sources, int used, int max)
{
    static AssetFileRef refs[SOURCES_PER_FOLDER];
    int count = asset_core_files(folder, refs, SOURCES_PER_FOLDER), i;

    for (i = 0; i < count && used < max; i++, used++) {
        snprintf(sources[used].mod, sizeof sources[used].mod, "%s", refs[i].mod);
        snprintf(sources[used].file, sizeof sources[used].file, "%s", refs[i].file);
        sources[used].content = content;
    }
    return used;
}

int vehicle_mods_sources(ItemSource *sources, int max)
{
    int used = add_folder("items", 0, sources, 0, max);

    return add_folder(CONTENT_FOLDER, 1, sources, used, max);
}

int vehicle_mods_reload(int client)
{
    static ItemSource sources[SOURCES_PER_FOLDER * 2];
    int count, i, previous = applied;

    /* A build with the original tables has no room for new types. */
    if (SR_OBJECTTYPE_CAPACITY < CONTENT_OBJECT_TYPES_BASE + CONTENT_NEW_VEHICLE_TYPES)
        return 0;
    /* Take the old types away first: a mod that stops must not leave its types in the table. */
    for (i = 0; i < previous; i++)
        memset(&sr_objecttypes[CONTENT_OBJECT_TYPES_BASE + i], 0, sizeof sr_objecttypes[0]);
    applied = 0;
    traffic_count = 0;
    memset(visual, 0xff, sizeof visual);
    count = vehicle_mods_sources(sources, (int)(sizeof sources / sizeof sources[0]));
    vehicle_catalog_build(&catalog, sources, count, read_file, NULL, client);
    for (i = 0; i < catalog.count; i++) {
        vehicletype_setup_mod(CONTENT_OBJECT_TYPES_BASE + i, &catalog.entries[i].record);
        visual[i].model = registry_number(ASSET_KIND_MODEL, catalog.entries[i].mod, catalog.entries[i].record.model);
        visual[i].texture = registry_number(ASSET_KIND_TEXTURE, catalog.entries[i].mod, catalog.entries[i].record.texture);
        visual[i].wheel_model = registry_number(ASSET_KIND_MODEL, catalog.entries[i].mod, catalog.entries[i].record.wheel_model);
        visual[i].wheel_texture =
            registry_number(ASSET_KIND_TEXTURE, catalog.entries[i].mod, catalog.entries[i].record.wheel_texture);
        if (catalog.entries[i].record.traffic)
            traffic[traffic_count++] = CONTENT_OBJECT_TYPES_BASE + i;
    }
    applied = catalog.count;
    return applied;
}

const VehicleCatalog *vehicle_mods_catalog(void)
{
    return &catalog;
}

int vehicle_mods_model(int type)
{
    const int index = type - CONTENT_OBJECT_TYPES_BASE;

    return index >= 0 && index < applied ? visual[index].model : -1;
}

int vehicle_mods_texture(int type)
{
    const int index = type - CONTENT_OBJECT_TYPES_BASE;

    return index >= 0 && index < applied ? visual[index].texture : -1;
}

int vehicle_mods_wheel_model(int type)
{
    const int index = type - CONTENT_OBJECT_TYPES_BASE;

    return index >= 0 && index < applied ? visual[index].wheel_model : -1;
}

int vehicle_mods_wheel_texture(int type)
{
    const int index = type - CONTENT_OBJECT_TYPES_BASE;

    return index >= 0 && index < applied ? visual[index].wheel_texture : -1;
}

int vehicle_mods_traffic_count(void)
{
    return traffic_count;
}

int vehicle_mods_traffic_type(int pick)
{
    return traffic_count > 0 && pick >= 0 ? traffic[pick % traffic_count] : -1;
}

int vehicle_mods_find(const char *mod, const char *name)
{
    return vehicle_catalog_find(&catalog, mod, name);
}
