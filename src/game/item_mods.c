/* The item types that the mods add: the records of items/*.ini go into the item type table, after the 27 types of the base.
 *
 * The server and the client read the same files in the same order, so the same number names the same type on both sides
 * (item_catalog.h). The base types never change. The table holds CONTENT_ITEM_TYPES records, and the new types use the
 * places from CONTENT_ITEM_TYPES_BASE to CONTENT_ITEM_TYPES_WIRE.
 */
#include "item_mods.h"

#include <stdio.h>
#include <string.h>

#include "asset_core.h"
#include "bullets.h"
#include "vehicle_mods.h"
#include "sr_runtime.h"

#define RECOIL_SCALE 0.25

typedef struct Visual {
    int model, texture, sound;
} Visual;

static ItemCatalog catalog;
static Visual visual[CONTENT_NEW_ITEM_TYPES];
static int applied;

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

/* The inverse of the moment of inertia of a box of mass 3 around each axis (as setupitemtypes does). */
static float box_inverse(float a, float b)
{
    return (float)(1.0 / (((double)a * a + (double)b * b) / 3.0));
}

static void fill(ItemType *t, const ItemRecord *r, int index)
{
    int k;

    strcpy(t->name, r->title);
    t->price = r->price;
    t->mass = r->mass;
    t->is_gun = r->gun;
    t->one_handed = r->one_handed;
    t->fire_delay = r->fire_delay;
    t->bullet_type = r->bullet_type;
    if (r->own_bullet) {
        BulletType bullet = {0};

        bullet.mass = r->bullet_mass;
        bullet.drag = r->bullet_drag;
        bullet.caliber = r->bullet_caliber;
        bullet.length = r->bullet_length;
        bullet.unk_14 = 1.5f; /* the value of the base types */
        t->bullet_type = bullettype_set_mod(index, &bullet);
    }
    t->client_param = r->client_param;
    t->ammo = r->ammo;
    t->bullet_speed = r->bullet_speed;
    t->spread = r->spread;
    t->muzzle.x = r->muzzle[0];
    t->muzzle.y = r->muzzle[1];
    t->muzzle.z = r->muzzle[2];
    t->grip.x = r->grip[0];
    t->grip.y = r->grip[1];
    t->grip.z = r->grip[2];
    t->size.x = r->size[0];
    t->size.y = r->size[1];
    t->size.z = r->size[2];
    for (k = 0; k < 4; k++)
        t->shape[k] = 0.0f;
    /* The product stays in a double register. Only the last store rounds. */
    t->recoil = (float)((double)bullettype_get(t->bullet_type)->mass * r->bullet_speed * RECOIL_SCALE);
    t->inv_inertia.x = box_inverse(t->size.y, t->size.z);
    t->inv_inertia.y = box_inverse(t->size.x, t->size.z);
    t->inv_inertia.z = box_inverse(t->size.x, t->size.y);
}

/* The number that a registry holds for a name of a record, or -1. */
static int registry_number(int kind, const char *mod, const char *name)
{
    const AssetRegistry *registry = asset_core_registry(kind);

    return name[0] != 0 && registry != NULL ? asset_registry_find(registry, mod, name) : -1;
}

/* The type number that a name of a fits_in list gives: a base type by its name, or a record of the same mod. */
static int fits_in_type(const char *mod, const char *token)
{
    int k;

    for (k = 0; k < NUM_ITEM_TYPES; k++)
        if (equal_no_case(sr_itemtypes[k].name, token))
            return k;
    return item_catalog_find(&catalog, mod, token);
}

/* Fill the fits_in row of a new type from the list of its record. A name that gives no type is left out. */
static void resolve_fits_in(int index)
{
    const ItemCatalogEntry *entry = &catalog.entries[index];
    ItemType *t = &sr_itemtypes[CONTENT_ITEM_TYPES_BASE + index];
    char list[ITEM_RECORD_LIST_SIZE];
    char *token, *next;

    snprintf(list, sizeof list, "%s", entry->record.fits_in);
    for (token = list; token != NULL && *token != 0; token = next) {
        char *end;
        int parent;

        next = strchr(token, ',');
        if (next != NULL)
            *next++ = 0;
        while (*token == ' ')
            token++;
        end = token + strlen(token);
        while (end > token && end[-1] == ' ')
            *--end = 0;
        parent = fits_in_type(entry->mod, token);
        if (parent >= 0 && parent < SR_ITEMTYPE_CAPACITY)
            t->fits_in[parent] = 1;
    }
}

int item_mods_reload(int client)
{
    static ItemSource sources[ASSET_MAX_MODS * 64 * 2];
    int count, i, previous = applied;

    /* A build with the original tables has no room for new types. */
    if (SR_ITEMTYPE_CAPACITY < CONTENT_ITEM_TYPES_WIRE)
        return 0;
    /* Take the old types away first: a mod that stops must not leave its types in the table. */
    for (i = 0; i < previous; i++)
    {
        memset(&sr_itemtypes[CONTENT_ITEM_TYPES_BASE + i], 0, sizeof sr_itemtypes[0]);
        bullettype_set_mod(i, NULL);
    }
    memset(visual, 0, sizeof visual);
    applied = 0;
    /* The files of items/ and of content/: the catalog takes the sections of its own type. */
    count = vehicle_mods_sources(sources, (int)(sizeof sources / sizeof sources[0]));
    item_catalog_build(&catalog, sources, count, read_file, NULL, client);
    for (i = 0; i < catalog.count; i++) {
        const ItemCatalogEntry *entry = &catalog.entries[i];

        fill(&sr_itemtypes[CONTENT_ITEM_TYPES_BASE + i], &entry->record, i);
        visual[i].model = registry_number(ASSET_KIND_MODEL, entry->mod, entry->record.model);
        visual[i].texture = registry_number(ASSET_KIND_TEXTURE, entry->mod, entry->record.texture);
        visual[i].sound = registry_number(ASSET_KIND_SOUND, entry->mod, entry->record.sound_fire);
    }
    for (i = 0; i < catalog.count; i++)
        resolve_fits_in(i);
    applied = catalog.count;
    return applied;
}

const ItemCatalog *item_mods_catalog(void)
{
    return &catalog;
}

int item_mods_find(const char *mod, const char *name)
{
    return item_catalog_find(&catalog, mod, name);
}

static const Visual *visual_of(int type)
{
    const int index = type - CONTENT_ITEM_TYPES_BASE;

    return index >= 0 && index < applied ? &visual[index] : NULL;
}

int item_mods_model(int type)
{
    const Visual *v = visual_of(type);

    return v != NULL ? v->model : -1;
}

int item_mods_texture(int type)
{
    const Visual *v = visual_of(type);

    return v != NULL ? v->texture : -1;
}

int item_mods_sound_fire(int type)
{
    const Visual *v = visual_of(type);

    return v != NULL ? v->sound : -1;
}
