/* The bullets: the bullet types, a new bullet and the end of its life.
 *
 * The bullets are a packed list of up to 16384 (sr_bullets, sr_numofbullets): a bullet at
 * the end of its life takes the last bullet into its place.
 */
#include "bullets.h"

#include <math.h>
#include <string.h>

#include "sr_runtime.h"
#include "vectors.h"

#define MAX_BULLETS 0x4000

/* Game globals. */
#define g_xaxis sr_data_xaxis       /* (1 0 0) */
#define g_yaxis sr_data_yaxis       /* (0 1 0) */

static const BulletType bullettypes[4] = {
    { 0.01f, 0.0045603672f, 0.00762f, 0.039f, 0.0f, 1.5f },   /* 7.62x39 (AK-47) */
    { 0.0062f, 0.0039160457f, 0.00556f, 0.045f, 0.0f, 1.5f }, /* 5.56x45 (M-16) */
    { 0.008f, 0.0079521555f, 0.009f, 0.019f, 0.0f, 1.5f },    /* 9x19 (MP5, Uzi, 9mm) */
    { 0.016f, 0.0058320719f, 0.0109f, 0.032f, 0.0f, 1.5f },   /* .44 Magnum */
};

/* The room for the types of the mods: one for each new item type. A build with the original tables has none. */
#ifdef SR_OVERROSA_TABLES
#include "../common/content_limits.h"
#define MOD_BULLET_TYPES CONTENT_NEW_ITEM_TYPES
#else
#define MOD_BULLET_TYPES 1
#endif
static BulletType mod_bullets[MOD_BULLET_TYPES];
static unsigned char mod_bullet_used[MOD_BULLET_TYPES];

const BulletType *bullettype_get(int type)
{
    int index = type - BULLET_TYPES_BASE;

    if (type >= 0 && type < BULLET_TYPES_BASE)
        return &g_bullettypes[type];
    /* The type can come from a server. A number that the tables do not hold uses the first type. */
    if (index >= 0 && index < bullettype_mod_capacity() && mod_bullet_used[index])
        return &mod_bullets[index];
    return &g_bullettypes[0];
}

int bullettype_mod_capacity(void)
{
#ifdef SR_OVERROSA_TABLES
    return MOD_BULLET_TYPES;
#else
    return 0;
#endif
}

int bullettype_set_mod(int index, const BulletType *data)
{
    if (index < 0 || index >= bullettype_mod_capacity())
        return -1;
    if (data == NULL) {
        memset(&mod_bullets[index], 0, sizeof mod_bullets[index]);
        mod_bullet_used[index] = 0;
    } else {
        mod_bullets[index] = *data;
        mod_bullet_used[index] = 1;
    }
    return BULLET_TYPES_BASE + index;
}

void setupbullettypes(void)
{
    memcpy(g_bullettypes, bullettypes, sizeof bullettypes);
}

/* A new bullet of a type at pos with the velocity vel. side, up and back are a frame: back is
 * the opposite of the velocity. Returns the index of the bullet, or -1 when the list is full. */
int createbullet(int type, const vec3 *pos, const vec3 *vel, int owner)
{
    int n = sr_numofbullets;
    Bullet *b;
    if (n >= MAX_BULLETS)
        return -1;
    b = &sr_bullets[n];
    memset(b, 0, sizeof *b);
    b->type = type;
    b->owner = owner;
    b->ttl = 600;
    memcpy(&b->pos, pos, sizeof b->pos);
    memcpy(&b->pos_prev, pos, sizeof b->pos_prev);
    b->back.x = -vel->x;
    b->back.y = -vel->y;
    b->back.z = -vel->z;
    normalizevector(&b->back, &b->back);
    /* side = back x an axis: the x axis when back is near the y axis, else the y axis. */
    if (0.7070000171661377 <= fabs(b->back.y)) {
        b->side.x = (float)(g_xaxis.y * b->back.z - g_xaxis.z * b->back.y);
        b->side.y = (float)(b->back.x * g_xaxis.z - g_xaxis.x * b->back.z);
        b->side.z = (float)(b->back.y * g_xaxis.x - g_xaxis.y * b->back.x);
    } else {
        b->side.x = (float)(g_yaxis.y * b->back.z - g_yaxis.z * b->back.y);
        b->side.y = (float)(g_yaxis.z * b->back.x - g_yaxis.x * b->back.z);
        b->side.z = (float)(g_yaxis.x * b->back.y - b->back.x * g_yaxis.y);
    }
    normalizevector(&b->side, &b->side);
    b->up.x = (float)(b->side.z * b->back.y - b->side.y * b->back.z);
    b->up.y = (float)(b->side.x * b->back.z - b->side.z * b->back.x);
    b->up.z = (float)(b->back.x * b->side.y - b->back.y * b->side.x);
    normalizevector(&b->up, &b->up);
    b->vel = *vel;
    sr_stats.numofbullets++;
    b->mass = bullettype_get(type)->mass;
    b->gravity = 0.0027222223579883575f;
    sr_numofbullets = n + 1;
    return n;
}

/* Count down the life of each bullet. A bullet at the end of its life takes the last bullet
 * into its place. The moved bullet gets the test again, so it loses one more tick. */
void bullettimetolive(void)
{
    Bullet *bullets = sr_bullets;
    Bullet *b = bullets;
    int n = sr_numofbullets; /* a local count stays in a register */
    int i = 0;
    while (i < n) {
        if (b->ttl < 0x10000)
            b->ttl--;
        if (b->ttl >= 1) {
            i++;
            b++;
            continue;
        }
        n--;
        if (i == n)
            break;
        *b = bullets[n];
    }
    sr_numofbullets = n;
}
