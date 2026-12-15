/* The bullets. See bullets.c. */
#ifndef SR_BULLETS_H
#define SR_BULLETS_H

#include "sr_runtime.h"
#include "sr_types.h"

/* A bullet type: real cartridge data in kilograms and meters. ItemType.bullet_type selects
 * one. */


/* The four bullet types (setupbullettypes). */
#define g_bullettypes sr_data_bullettypes

/* The bullet types that mods add (slice S3): the numbers from BULLET_TYPES_BASE up. A number that no type holds gives type 0. */
#define BULLET_TYPES_BASE 4
const BulletType *bullettype_get(int type);
/* Put the type BULLET_TYPES_BASE + index, or take it away when "data" is NULL. Returns the number, or -1 for a bad index. */
int bullettype_set_mod(int index, const BulletType *data);
int bullettype_mod_capacity(void);

void setupbullettypes(void);
int createbullet(int type, const vec3 *pos, const vec3 *vel, int owner);
void bullettimetolive(void);

/* bullet_sim.c */
void bulletsimulation(void);

#endif /* SR_BULLETS_H */
