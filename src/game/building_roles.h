/* The role of each building of the city: the label, the title and the named points that a building file of version 11 gives
 * (slice S5b of docs/modular.md). The table lives apart from the city record, so the record keeps the layout of the original
 * game. A building with no role has the default of its kind. */
#ifndef SR_BUILDING_ROLES_H
#define SR_BUILDING_ROLES_H

#include "building_chunks.h"

/* Forget every role. createlevel calls it before it places the buildings. */
void building_roles_clear(void);

/* Keep the role and the points of the chunks for the building with this number in the city. A building with no role in the
 * chunks is not kept. */
void building_roles_set(int building, const BuildingChunks *chunks);

/* The role of a building, or NULL. */
const BuildingRole *building_role(int building);

/* The label of the shop of a building: its role label, else the default label of its kind ("gun" for a gun store, "cars" for a
 * car market, "clothes" for a clothes shop), else "". "kind" is the building type of the city record. */
const char *building_shop_label(int building, int building_type);

/* The most rows of the shop of a building: the role value (when it is above 0), else "default_rows". */
int building_shop_rows(int building, int default_rows);

/* The number of named points of a building, and the point with a name (NULL when there is none). */
int building_anchor_count(int building);
const BuildingAnchor *building_anchor(int building, const char *name);

#endif /* SR_BUILDING_ROLES_H */
