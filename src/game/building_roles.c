/* The role of each building of the city. See building_roles.h. */
#include "building_roles.h"

#include <stdlib.h>
#include <string.h>

#define ROLE_BUILDINGS 1024

typedef struct Slot {
    BuildingRole role;
    int anchor_count;
    BuildingAnchor *anchors;
} Slot;

static Slot slots[ROLE_BUILDINGS];

void building_roles_clear(void)
{
    int i;

    for (i = 0; i < ROLE_BUILDINGS; i++)
        free(slots[i].anchors);
    memset(slots, 0, sizeof slots);
}

void building_roles_set(int building, const BuildingChunks *chunks)
{
    Slot *slot;

    if (building < 0 || building >= ROLE_BUILDINGS || chunks == NULL || !chunks->role.present)
        return;
    slot = &slots[building];
    free(slot->anchors);
    memset(slot, 0, sizeof *slot);
    slot->role = chunks->role;
    if (chunks->anchor_count > 0) {
        slot->anchors = malloc((size_t)chunks->anchor_count * sizeof *slot->anchors);
        if (slot->anchors != NULL) {
            memcpy(slot->anchors, chunks->anchors, (size_t)chunks->anchor_count * sizeof *slot->anchors);
            slot->anchor_count = chunks->anchor_count;
        }
    }
}

const BuildingRole *building_role(int building)
{
    if (building < 0 || building >= ROLE_BUILDINGS || !slots[building].role.present)
        return NULL;
    return &slots[building].role;
}

const char *building_shop_label(int building, int building_type)
{
    const BuildingRole *role = building_role(building);

    if (role != NULL && role->label[0] != 0)
        return role->label;
    switch (building_type) {
    case 7:
        return "gun";
    case 2:
        return "cars";
    case 4:
        return "clothes";
    default:
        return "";
    }
}

int building_shop_rows(int building, int default_rows)
{
    const BuildingRole *role = building_role(building);

    return role != NULL && role->max_rows > 0 && role->max_rows < default_rows ? role->max_rows : default_rows;
}

int building_anchor_count(int building)
{
    return building >= 0 && building < ROLE_BUILDINGS ? slots[building].anchor_count : 0;
}

const BuildingAnchor *building_anchor(int building, const char *name)
{
    int i;

    if (building < 0 || building >= ROLE_BUILDINGS || name == NULL)
        return NULL;
    for (i = 0; i < slots[building].anchor_count; i++)
        if (strcmp(slots[building].anchors[i].name, name) == 0)
            return &slots[building].anchors[i];
    return NULL;
}
