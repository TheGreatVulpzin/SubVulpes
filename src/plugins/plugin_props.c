/* The property table of the plugin API. See sv_game_props.h.
 *
 * Each row names one number of the game. The calls below find the record, check the operation, the slot and the range,
 * and then write the field. A row can add a check before the write and a step after it, for the numbers that other
 * records or the clients must follow. */
#include "plugin_host.h"
#include "plugin_train.h"
#include "plugin_entities.h"
#include "plugin_props.h"
#include "plugin_damage.h"
#include "plugin_game_internal.h"
#include "events.h"
#include "objects.h"
#include "player.h"
#include "humans.h"
#include "items.h"
#include "server.h"
#include "sr_runtime.h"
#include "sr_server.h"
#include <string.h>

/* The longest change that one add gives to a velocity, in units for each tick. */
#define PUSH_MAX 64.0

#define FIELD(function, expression) \
    static void *function(int32_t i, uint32_t s) { (void)s; return &(expression); }

FIELD(player_godmode, sr_players[i].godmode)
FIELD(player_admin, sr_players[i].is_admin)
FIELD(player_team, sr_players[i].team)
FIELD(human_health, sr_humans[i].health)
FIELD(human_bleeding, sr_humans[i].bleeding)
FIELD(human_stun, sr_humans[i].stun_timer)
FIELD(human_protect, sr_humans[i].protect_timer)
FIELD(human_despawn, sr_humans[i].despawn_timer)
FIELD(human_bone_velocity, sr_humans[i].bones[s].vel)
FIELD(human_bone_mass, sr_humans[i].bones[s].mass)
FIELD(object_velocity, sr_objects[i].vel)
FIELD(item_velocity, sr_items[i].vel)
FIELD(item_angular_velocity, sr_items[i].angvel)
FIELD(item_frozen, sr_items[i].at_rest)
FIELD(human_damage_taken, *sv_damage_field_human_taken(i))
FIELD(human_damage_dealt, *sv_damage_field_human_dealt(i))
FIELD(object_damage_taken, *sv_damage_field_object_taken(i))
FIELD(item_ammo, sr_items[i].ammo)
FIELD(item_trigger, sr_items[i].trigger_ticks)
FIELD(item_ttl, sr_items[i].time_to_live)
FIELD(object_ttl, sr_objects[i].time_to_live)
FIELD(object_health, sr_objects[i].health)
FIELD(object_color, sr_objects[i].color)
FIELD(object_key_away, sr_objects[i].key_away)
FIELD(train_stop, sr_objects[i].stop_ticks)
FIELD(train_target, sr_objects[i].track_target)
FIELD(train_last, sr_objects[i].track_last)
FIELD(account_ban, sr_data_accounts.records[i].ban_time)

/* Values that the host computes. The getter fills a static value, and the property table reads it at once. */
static void *train_off_track(int32_t i, uint32_t s)
{
    static int value;
    (void)s;
    value = sv_train_off_track_ticks(i);
    return &value;
}

static void *train_derailed(int32_t i, uint32_t s)
{
    static int value;
    (void)s;
    value = sv_train_derailed(i);
    return &value;
}

static struct {
    SvOwner owner;
    SvEntity human;
    uint64_t reset;
    int first;
} despawn_restore[SR_HUMAN_CAPACITY];

static SvResult despawn_check(int32_t index, SvValue value)
{
    (void)value;
    return sr_humans[index].active && sr_humans[index].health <= -4 ? SV_OK : SV_STATE;
}

static void despawn_note(int32_t index, SvOwner owner)
{
    SvEntity human = sv_entity_at(SV_ENTITY_HUMAN, index);
    if (!despawn_restore[index].owner || despawn_restore[index].human != human ||
        despawn_restore[index].reset != sv_game_reset_sequence())
        despawn_restore[index].first = sr_humans[index].despawn_timer;
    despawn_restore[index].owner = owner;
    despawn_restore[index].human = human;
    despawn_restore[index].reset = sv_game_reset_sequence();
}

/* The arm pose of a human: a plugin turns on the pose of each arm (mask bit 1 << side) and sets its hand target.
 * The entry belongs to one human reference in one world. The last plugin that writes the mask owns the cleanup. */
static struct {
    SvOwner owner;
    SvEntity human;
    uint64_t reset;
    int32_t mask;
    vec3 target[2];
} arms[SR_HUMAN_CAPACITY];

/* Forgets an entry of another human or of an older world, so a reused slot starts with no pose. */
static void arm_fresh(int32_t index)
{
    SvEntity human = sv_entity_at(SV_ENTITY_HUMAN, index);
    if (arms[index].human != human || arms[index].reset != sv_game_reset_sequence()) {
        memset(&arms[index], 0, sizeof arms[index]);
        arms[index].human = human;
        arms[index].reset = sv_game_reset_sequence();
    }
}

static void *human_arm_pose(int32_t i, uint32_t s)
{
    (void)s;
    arm_fresh(i);
    return &arms[i].mask;
}

static void *human_arm_target(int32_t i, uint32_t s)
{
    arm_fresh(i);
    return &arms[i].target[s];
}

static SvResult arm_target_set(int32_t index, uint32_t slot, SvVector value)
{
    arm_fresh(index);
    arms[index].target[slot].x = value.x;
    arms[index].target[slot].y = value.y;
    arms[index].target[slot].z = value.z;
    return SV_OK;
}

int sv_props_arm_target(int32_t human, int32_t side, float target[3])
{
    if ((uint32_t)human >= SR_HUMAN_CAPACITY || (uint32_t)side > 1 || !arms[human].owner ||
        !(arms[human].mask & (1 << side)) || arms[human].reset != sv_game_reset_sequence() ||
        sv_entity_resolve(SV_ENTITY_HUMAN, arms[human].human) != human)
        return 0;
    target[0] = arms[human].target[side].x;
    target[1] = arms[human].target[side].y;
    target[2] = arms[human].target[side].z;
    return 1;
}

/* The walk scale of a human (N80). The entry belongs to one human reference in one world, and the last plugin that
 * writes it owns the cleanup. A fresh entry has scale 1. */
static struct {
    SvOwner owner;
    SvEntity human;
    uint64_t reset;
    float scale;
} walks[SR_HUMAN_CAPACITY];

/* Forgets an entry of another human or of an older world, so a reused slot walks at the speed of the game. */
static void walk_fresh(int32_t index)
{
    SvEntity human = sv_entity_at(SV_ENTITY_HUMAN, index);
    if (walks[index].human != human || walks[index].reset != sv_game_reset_sequence() || !walks[index].owner) {
        memset(&walks[index], 0, sizeof walks[index]);
        walks[index].human = human;
        walks[index].reset = sv_game_reset_sequence();
        walks[index].scale = 1.0f;
    }
}

static void *human_walk_scale(int32_t i, uint32_t s)
{
    (void)s;
    walk_fresh(i);
    return &walks[i].scale;
}

/* A client moves the body of a real player itself, so only a body with no player or with a bot takes a scale. */
static int walk_body(int32_t index)
{
    int player = sr_humans[index].player_id;
    return player == -1 || ((uint32_t)player < SR_MAX_PLAYER && sr_players[player].is_bot);
}

static SvResult walk_check(int32_t index, SvValue value)
{
    (void)value;
    return walk_body(index) ? SV_OK : SV_DENIED;
}

float sv_props_walk_scale(int32_t human)
{
    if ((uint32_t)human >= SR_HUMAN_CAPACITY || !walks[human].owner || walks[human].reset != sv_game_reset_sequence() ||
        sv_entity_resolve(SV_ENTITY_HUMAN, walks[human].human) != human || !walk_body(human))
        return 1.0f;
    return walks[human].scale;
}

/* The bot teams that take a human as a teammate (N83): bit t is the team t of sr_players. The entry belongs to one human
 * reference in one world, and the last plugin that writes it owns the cleanup. A fresh entry has mask 0. */
static struct {
    SvOwner owner;
    SvEntity human;
    uint64_t reset;
    int32_t mask;
} friends[SR_HUMAN_CAPACITY];

/* Forgets an entry of another human or of an older world, so a reused slot is a normal target again. */
static void friend_fresh(int32_t index)
{
    SvEntity human = sv_entity_at(SV_ENTITY_HUMAN, index);
    if (friends[index].human != human || friends[index].reset != sv_game_reset_sequence() || !friends[index].owner) {
        memset(&friends[index], 0, sizeof friends[index]);
        friends[index].human = human;
        friends[index].reset = sv_game_reset_sequence();
    }
}

static void *human_ai_friend(int32_t i, uint32_t s)
{
    (void)s;
    friend_fresh(i);
    return &friends[i].mask;
}

int sv_props_ai_friend(int32_t human, int32_t team)
{
    if ((uint32_t)human >= SR_HUMAN_CAPACITY || (uint32_t)team > 7 || !friends[human].owner ||
        friends[human].reset != sv_game_reset_sequence() ||
        sv_entity_resolve(SV_ENTITY_HUMAN, friends[human].human) != human)
        return 0;
    return (friends[human].mask >> team) & 1;
}

/* A row of a table with one value for each type: the record is 0 and the slot is the type. */
#define TYPE_FIELD(function, expression) \
    static void *function(int32_t i, uint32_t s) { (void)i; return &(expression); }

TYPE_FIELD(item_type_price, sr_itemtypes[s].price)
TYPE_FIELD(item_type_mass, sr_itemtypes[s].mass)
TYPE_FIELD(item_type_fire_delay, sr_itemtypes[s].fire_delay)
TYPE_FIELD(item_type_bullet, sr_itemtypes[s].bullet_type)
TYPE_FIELD(item_type_speed, sr_itemtypes[s].bullet_speed)
TYPE_FIELD(item_type_spread, sr_itemtypes[s].spread)
TYPE_FIELD(item_type_recoil, sr_itemtypes[s].recoil)
TYPE_FIELD(item_type_ammo, sr_itemtypes[s].ammo)
TYPE_FIELD(bullet_type_mass, sr_data_bullettypes[s].mass)
TYPE_FIELD(bullet_type_drag, sr_data_bullettypes[s].drag)
/* A row with one value for the whole world. */
#define WORLD_FIELD(function, expression)     static void *function(int32_t i, uint32_t s) { (void)i; (void)s; return &(expression); }

WORLD_FIELD(world_state, sr_game.state)
WORLD_FIELD(world_timer, sr_game.timer)
WORLD_FIELD(world_round_time, sr_game.round_time)
WORLD_FIELD(world_wait_time, sr_game.wait_time)
WORLD_FIELD(world_end_time, sr_game.end_time)
WORLD_FIELD(world_clock, sr_data_game_world.clock)

/* A bot cannot be an admin. */
static SvResult admin_check(int32_t index, SvValue value)
{
    (void)value;
    return sr_players[index].is_bot ? SV_INVALID : SV_OK;
}

/* The connections of the player follow the flag, as the password login does. */
static void admin_after(int32_t index)
{
    int i;
    for (i = 0; i < sr_numofconnections; ++i)
        if (sr_connections[i].player_id == index)
            sr_connections[i].is_admin = sr_players[index].is_admin;
}

/* The human of the player follows the team, and the clients get the player update. */
static void team_after(int32_t index)
{
    if (sr_players[index].human_id >= 0)
        sr_humans[sr_players[index].human_id].team = sr_players[index].team;
    createevent_updateplayer(index);
}

/* A piece of the train belongs to the track system, which ends its life. */
static SvResult train_check(int32_t index, SvValue value)
{
    (void)value;
    return sr_objects[index].type >= 12 ? SV_DENIED : SV_OK;
}

/* The world clock grows by 10 on each tick, and the periodic jobs run when it is a multiple of 36000, 18000 or 54000. */
/* A value that is not a multiple of 10 would skip all of them. */
static SvResult clock_check(int32_t index, SvValue value)
{
    (void)index;
    return value.i % 10 == 0 ? SV_OK : SV_INVALID;
}

/* The stop of a train at a station is the stop_ticks of its locomotive (type 12). The bogies and every other object are refused. */
static SvResult locomotive_check(int32_t index, SvValue value)
{
    (void)value;
    return sr_objects[index].type == 12 ? SV_OK : SV_DENIED;
}

static SvResult bone_add(int32_t index, uint32_t slot, SvVector change)
{
    vec3 *vel = &sr_humans[index].bones[slot].vel;
    vel->x += change.x;
    vel->y += change.y;
    vel->z += change.z;
    return SV_OK;
}

static SvResult bone_set(int32_t index, uint32_t slot, SvVector value)
{
    sr_humans[index].bones[slot].vel = (vec3){ value.x, value.y, value.z };
    return SV_OK;
}

/* A push on an object moves every particle of it. A piece of the train belongs to the track system. */
static SvResult object_add(int32_t index, uint32_t slot, SvVector change)
{
    const Object *ob = &sr_objects[index];
    int i;
    (void)slot;
    if (ob->type >= 12)
        return SV_DENIED;
    if (ob->num_particles < 0 || ob->num_particles > 64)
        return SV_FAILED;
    for (i = 0; i < ob->num_particles; ++i)
        if (ob->particles[i] < 0 || ob->particles[i] >= SR_MAX_PARTICLE)
            return SV_FAILED;
    for (i = 0; i < ob->num_particles; ++i) {
        vec3 *vel = &sr_particles[ob->particles[i]].vel;
        vel->x += change.x;
        vel->y += change.y;
        vel->z += change.z;
    }
    return SV_OK;
}

static int finite(float value)
{
    return value == value && value - value == 0.0f;
}

/* A held item or an item in a chest follows its parent, so a speed on it does nothing. */
static int item_free(const Item *it)
{
    return it->parent_human == -1 && it->parent_item == -1;
}

/* An item at rest skips its physics, so a new speed wakes it. */
static SvResult item_velocity_set(int32_t index, uint32_t slot, SvVector value)
{
    Item *it = &sr_items[index];
    (void)slot;
    if (!item_free(it))
        return SV_STATE;
    it->vel.x = value.x;
    it->vel.y = value.y;
    it->vel.z = value.z;
    it->at_rest = 0;
    return SV_OK;
}

static SvResult item_velocity_add(int32_t index, uint32_t slot, SvVector change)
{
    Item *it = &sr_items[index];
    (void)slot;
    if (!item_free(it))
        return SV_STATE;
    it->vel.x += change.x;
    it->vel.y += change.y;
    it->vel.z += change.z;
    it->at_rest = 0;
    return SV_OK;
}

/* The physics makes the angular velocity from the angular momentum: its part along each row of the rotation, times the
 * inverse inertia. This is the momentum that gives the angular velocity w. An axis with no inertia cannot spin. */
static int spin_momentum(const Item *it, SvVector w, vec3 *out)
{
    const float inverse[3] = { it->inv_inertia.x, it->inv_inertia.y, it->inv_inertia.z };
    int k;
    out->x = out->y = out->z = 0.0f;
    for (k = 0; k < 3; ++k) {
        float along;
        if (inverse[k] <= 0.0f)
            continue;
        along = (w.x * it->rot[k].x + w.y * it->rot[k].y + w.z * it->rot[k].z) / inverse[k];
        out->x += along * it->rot[k].x;
        out->y += along * it->rot[k].y;
        out->z += along * it->rot[k].z;
    }
    return finite(out->x) && finite(out->y) && finite(out->z);
}

static SvResult item_spin_set(int32_t index, uint32_t slot, SvVector value)
{
    Item *it = &sr_items[index];
    vec3 momentum;
    (void)slot;
    if (!item_free(it))
        return SV_STATE;
    if (!spin_momentum(it, value, &momentum))
        return SV_FAILED;
    it->ang_momentum = momentum;
    it->angvel.x = value.x;
    it->angvel.y = value.y;
    it->angvel.z = value.z;
    it->at_rest = 0;
    return SV_OK;
}

static SvResult item_spin_add(int32_t index, uint32_t slot, SvVector change)
{
    Item *it = &sr_items[index];
    vec3 momentum;
    (void)slot;
    if (!item_free(it))
        return SV_STATE;
    if (!spin_momentum(it, change, &momentum))
        return SV_FAILED;
    it->ang_momentum.x += momentum.x;
    it->ang_momentum.y += momentum.y;
    it->ang_momentum.z += momentum.z;
    it->angvel.x += change.x;
    it->angvel.y += change.y;
    it->angvel.z += change.z;
    it->at_rest = 0;
    return SV_OK;
}

/* The game skips the physics of an item at rest, so the rest flag holds an item in the air. A held item and a door
 * (the door always runs its physics) cannot freeze. */
static SvResult frozen_check(int32_t index, SvValue value)
{
    const Item *it = &sr_items[index];
    (void)value;
    return item_free(it) && it->type != ITEM_DOOR ? SV_OK : SV_STATE;
}

/* A frozen item keeps no speed, so it does not launch when the plugin thaws it. */
static void frozen_after(int32_t index)
{
    Item *it = &sr_items[index];
    if (!it->at_rest)
        return;
    memset(&it->vel, 0, sizeof it->vel);
    memset(&it->angvel, 0, sizeof it->angvel);
    memset(&it->ang_momentum, 0, sizeof it->ang_momentum);
}

/* The client sets the color of a vehicle only when it reads the creation event, and it draws with that color at each frame.
 * So the server sends the event again. The client also resets the face life and the tires of that vehicle. */
static void object_color_after(int32_t index)
{
    createevent_createobject(index);
}

static const Prop props[] = {
    { "player.godmode", SV_ENTITY_PLAYER, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 1, player_godmode, NULL, NULL, NULL },
    { "player.admin", SV_ENTITY_PLAYER, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 1, player_admin, admin_check, admin_after, NULL },
    { "player.team", SV_ENTITY_PLAYER, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 7, player_team, NULL, team_after, NULL },
    { "human.health", SV_ENTITY_HUMAN, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, -100, 1000, human_health, NULL, NULL, NULL },
    { "human.bleeding", SV_ENTITY_HUMAN, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 1, human_bleeding, NULL, NULL, NULL },
    { "human.stun", SV_ENTITY_HUMAN, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 3600, human_stun, NULL, NULL, NULL },
    { "human.protect", SV_ENTITY_HUMAN, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 21600, human_protect, NULL, NULL, NULL },
    { "human.bone_velocity", SV_ENTITY_HUMAN, SV_PROP_VECTOR, 15, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, PUSH_MAX, human_bone_velocity, NULL, NULL, bone_add, 0, bone_set },
    { "object.velocity", SV_ENTITY_OBJECT, SV_PROP_VECTOR, 1, SV_PROP_GET | SV_PROP_ADD, 0, PUSH_MAX, object_velocity, NULL, NULL, object_add },
    { "human.damage_taken_scale", SV_ENTITY_HUMAN, SV_PROP_FLOAT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 100, human_damage_taken, NULL, NULL, NULL },
    { "human.damage_dealt_scale", SV_ENTITY_HUMAN, SV_PROP_FLOAT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 100, human_damage_dealt, NULL, NULL, NULL },
    { "object.damage_taken_scale", SV_ENTITY_OBJECT, SV_PROP_FLOAT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 100, object_damage_taken, NULL, NULL, NULL },
    { "item.ammo", SV_ENTITY_ITEM, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1000, item_ammo, NULL, NULL, NULL },
    { "item.time_to_live", SV_ENTITY_ITEM, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 65535, item_ttl, NULL, NULL, NULL },
    { "object.time_to_live", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 65535, object_ttl, train_check, NULL, NULL },
    { "object.health", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1000000, object_health, NULL, NULL, NULL },
    { "account.ban_time", SV_ENTITY_ACCOUNT, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1000000, account_ban, NULL, NULL, NULL },
    { "item_type.price", SV_ENTITY_WORLD, SV_PROP_INT, 27, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1000000, item_type_price, NULL, NULL, NULL, 1 },
    { "item_type.mass", SV_ENTITY_WORLD, SV_PROP_FLOAT, 27, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0.01, 1000, item_type_mass, NULL, NULL, NULL, 1 },
    { "item_type.fire_delay", SV_ENTITY_WORLD, SV_PROP_INT, 27, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 1, 3600, item_type_fire_delay, NULL, NULL, NULL, 1 },
    { "item_type.bullet_type", SV_ENTITY_WORLD, SV_PROP_INT, 27, SV_PROP_GET | SV_PROP_SET, 0, 3, item_type_bullet, NULL, NULL, NULL, 1 },
    { "item_type.bullet_speed", SV_ENTITY_WORLD, SV_PROP_FLOAT, 27, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 64, item_type_speed, NULL, NULL, NULL, 1 },
    { "item_type.spread", SV_ENTITY_WORLD, SV_PROP_FLOAT, 27, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1, item_type_spread, NULL, NULL, NULL, 1 },
    { "item_type.recoil", SV_ENTITY_WORLD, SV_PROP_FLOAT, 27, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 100, item_type_recoil, NULL, NULL, NULL, 1 },
    { "item_type.ammo", SV_ENTITY_WORLD, SV_PROP_INT, 27, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1000, item_type_ammo, NULL, NULL, NULL, 1 },
    { "bullet_type.mass", SV_ENTITY_WORLD, SV_PROP_FLOAT, 4, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1, bullet_type_mass, NULL, NULL, NULL, 1 },
    { "bullet_type.drag", SV_ENTITY_WORLD, SV_PROP_FLOAT, 4, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1, bullet_type_drag, NULL, NULL, NULL, 1 },
    { "world.state", SV_ENTITY_WORLD, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 1, 3, world_state, NULL, NULL, NULL },
    { "world.timer", SV_ENTITY_WORLD, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, 1000000, world_timer, NULL, NULL, NULL },
    { "world.round_time", SV_ENTITY_WORLD, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 600, 216000, world_round_time, NULL, NULL, NULL },
    { "world.wait_time", SV_ENTITY_WORLD, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 60, 216000, world_wait_time, NULL, NULL, NULL },
    { "world.end_time", SV_ENTITY_WORLD, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 60, 216000, world_end_time, NULL, NULL, NULL },
    { "item.velocity", SV_ENTITY_ITEM, SV_PROP_VECTOR, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, PUSH_MAX, item_velocity, NULL, NULL, item_velocity_add, 0, item_velocity_set },
    { "item.angular_velocity", SV_ENTITY_ITEM, SV_PROP_VECTOR, 1, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0, PUSH_MAX, item_angular_velocity, NULL, NULL, item_spin_add, 0, item_spin_set },
    { "item.frozen", SV_ENTITY_ITEM, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 1, item_frozen, frozen_check, frozen_after, NULL },
    { "human.bone_mass", SV_ENTITY_HUMAN, SV_PROP_FLOAT, 15, SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD, 0.5, 50000000, human_bone_mass, NULL, NULL, NULL },
    { "human.despawn", SV_ENTITY_HUMAN, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 3600, human_despawn, despawn_check, NULL, NULL },
    { "world.clock", SV_ENTITY_WORLD, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 0x3b537f, world_clock, clock_check, NULL, NULL },
    { "object.color", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 5, object_color, NULL, object_color_after, NULL },
    { "object.key_away", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 1, object_key_away, train_check, NULL, NULL },
    { "train.track_target", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET, 0, 0x7fffffff, train_target, NULL, NULL, NULL },
    { "train.track_last", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET, 0, 0x7fffffff, train_last, NULL, NULL, NULL },
    { "train.off_track_ticks", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET, 0, 0x7fffffff, train_off_track, NULL, NULL, NULL },
    { "train.derailed", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET, 0, 1, train_derailed, NULL, NULL, NULL },
    { "train.stop_ticks", SV_ENTITY_OBJECT, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 0x4b0, train_stop, locomotive_check, NULL, NULL },
    { "item.trigger_ticks", SV_ENTITY_ITEM, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 3600, item_trigger, NULL, NULL, NULL },
    { "human.arm_pose", SV_ENTITY_HUMAN, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 3, human_arm_pose, NULL, NULL, NULL },
    { "human.arm_target", SV_ENTITY_HUMAN, SV_PROP_VECTOR, 2, SV_PROP_GET | SV_PROP_SET, 0, 1.5, human_arm_target, NULL, NULL, NULL, 0, arm_target_set },
    { "human.walk_scale", SV_ENTITY_HUMAN, SV_PROP_FLOAT, 1, SV_PROP_GET | SV_PROP_SET, 0.25, 3, human_walk_scale, walk_check, NULL, NULL },
    { "human.ai_friend", SV_ENTITY_HUMAN, SV_PROP_INT, 1, SV_PROP_GET | SV_PROP_SET, 0, 255, human_ai_friend, NULL, NULL, NULL },
};

enum { GROUP_MAX = 8, ROW_MAX = 256 };

static struct {
    const Prop *rows;
    size_t count;
} groups[GROUP_MAX] = { { props, sizeof props / sizeof props[0] } };
static size_t group_count = 1;

static size_t row_count(void)
{
    size_t i, total = 0;
    for (i = 0; i < group_count; ++i)
        total += groups[i].count;
    return total;
}

/* The row with this id. Ids start at 1 and follow the order of the groups. */
static const Prop *row_at(uint32_t id)
{
    size_t i, index = id - 1;
    if (!id)
        return NULL;
    for (i = 0; i < group_count; ++i) {
        if (index < groups[i].count)
            return &groups[i].rows[index];
        index -= groups[i].count;
    }
    return NULL;
}

/* The first value of each slot of a restore row that a plugin changed, and the plugin that changed it last. A slot with
 * owner 0 holds the value of the game. */
enum { RESTORE_SLOTS = 32 };
static struct {
    SvValue first;
    SvOwner owner;
} restore_slot[ROW_MAX + 1][RESTORE_SLOTS];

static void restore_note(const Prop *p, uint32_t id, uint32_t slot, SvOwner owner, const void *field)
{
    if (!p->restore || slot >= RESTORE_SLOTS || id > ROW_MAX)
        return;
    if (!restore_slot[id][slot].owner) {
        restore_slot[id][slot].first.i = 0;
        if (p->type == SV_PROP_INT)
            restore_slot[id][slot].first.i = *(const int32_t *)field;
        else
            restore_slot[id][slot].first.f = *(const float *)field;
    }
    restore_slot[id][slot].owner = owner;
}

static int name_used(const char *name)
{
    size_t i, k;
    for (i = 0; i < group_count; ++i)
        for (k = 0; k < groups[i].count; ++k)
            if (!strcmp(groups[i].rows[k].name, name))
                return 1;
    return 0;
}

SvResult sv_props_add_group(const Prop *rows, size_t count)
{
    size_t i, k;
    if (!rows || !count)
        return SV_INVALID;
    for (i = 0; i < group_count; ++i)
        if (groups[i].rows == rows)
            return SV_OK;
    if (group_count >= GROUP_MAX || row_count() + count > ROW_MAX)
        return SV_LIMIT;
    for (i = 0; i < count; ++i) {
        const Prop *p = &rows[i];
        if (p->restore && (p->count > RESTORE_SLOTS || p->type == SV_PROP_VECTOR))
            return SV_INVALID;
        if (!p->name || !p->name[0] || strlen(p->name) >= SV_PROP_NAME_MAX || !p->field || !p->count ||
            (p->type != SV_PROP_INT && p->type != SV_PROP_FLOAT && p->type != SV_PROP_VECTOR) ||
            !(p->ops & (SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD)) ||
            (p->type == SV_PROP_VECTOR && (p->ops & SV_PROP_SET) && !p->set_vector) ||
            (p->type == SV_PROP_VECTOR && (p->ops & SV_PROP_ADD) && !p->add_vector) || name_used(p->name))
            return SV_INVALID;
        for (k = i + 1; k < count; ++k)
            if (!strcmp(p->name, rows[k].name))
                return SV_INVALID;
    }
    groups[group_count].rows = rows;
    groups[group_count].count = count;
    ++group_count;
    return SV_OK;
}


static SvResult context(SvOwner owner)
{
    return sv_plugins_context(owner) && sv_game_is_ready() ? SV_OK : SV_STATE;
}

static SvResult SV_CALL props_find(SvOwner owner, const char *name, uint32_t *id)
{
    size_t i, length, total = row_count();
    if (context(owner) != SV_OK)
        return SV_STATE;
    if (!name || !id)
        return SV_INVALID;
    length = strnlen(name, SV_PROP_NAME_MAX);
    if (!length || length >= SV_PROP_NAME_MAX)
        return SV_INVALID;
    for (i = 1; i <= total; ++i)
        if (!strcmp(row_at((uint32_t)i)->name, name)) {
            *id = (uint32_t)i;
            return SV_OK;
        }
    return SV_NOT_FOUND;
}

static SvResult SV_CALL props_info(SvOwner owner, uint32_t id, SvPropInfo *info)
{
    const Prop *p;
    if (context(owner) != SV_OK)
        return SV_STATE;
    if (!info || info->size < sizeof *info)
        return SV_INVALID;
    p = row_at(id);
    if (!p)
        return SV_NOT_FOUND;
    memset(info, 0, sizeof *info);
    info->size = sizeof *info;
    info->id = id;
    info->entity_kind = p->kind;
    info->type = p->type;
    info->count = p->count;
    info->ops = p->ops;
    info->min = p->min;
    info->max = p->max;
    strcpy(info->name, p->name);
    return SV_OK;
}

/* Steps that every call shares: the context, the property, the record, the operation and the slot. */
static SvResult locate(SvOwner owner, uint32_t id, SvEntity entity, uint32_t slot, uint32_t op, const Prop **row,
    int32_t *record)
{
    const Prop *p;
    if (context(owner) != SV_OK || (op != SV_PROP_GET && !sv_plugins_write_context(owner)))
        return SV_STATE;
    p = row_at(id);
    if (!p)
        return SV_NOT_FOUND;
    if (p->kind == SV_ENTITY_WORLD) {
        if (entity)
            return SV_INVALID;
        *record = 0;
    } else {
        *record = sv_entity_resolve(p->kind, entity);
        if (*record < 0)
            return SV_NOT_FOUND;
    }
    if (!(p->ops & op))
        return SV_DENIED;
    if (slot >= p->count)
        return SV_INVALID;
    *row = p;
    return SV_OK;
}

/* A vector must be finite and not longer than the max of the row. */
static int vector_ok(const Prop *p, SvVector v)
{
    double length2;
    if (!finite(v.x) || !finite(v.y) || !finite(v.z))
        return 0;
    length2 = (double)v.x * v.x + (double)v.y * v.y + (double)v.z * v.z;
    return length2 <= p->max * p->max;
}

static int in_range(const Prop *p, SvValue value)
{
    if (p->type == SV_PROP_INT)
        return value.i >= p->min && value.i <= p->max;
    return finite(value.f) && value.f >= p->min && value.f <= p->max;
}

static SvResult SV_CALL props_get(SvOwner owner, uint32_t id, SvEntity entity, uint32_t slot, SvValue *value)
{
    const Prop *p;
    int32_t record;
    const void *field;
    SvResult result = locate(owner, id, entity, slot, SV_PROP_GET, &p, &record);
    if (result != SV_OK)
        return result;
    if (!value)
        return SV_INVALID;
    field = p->field(record, slot);
    memset(value, 0, sizeof *value);
    if (p->type == SV_PROP_INT)
        value->i = *(const int32_t *)field;
    else if (p->type == SV_PROP_FLOAT)
        value->f = *(const float *)field;
    else {
        const vec3 *v = field;
        value->v.x = v->x;
        value->v.y = v->y;
        value->v.z = v->z;
    }
    return SV_OK;
}

static SvResult SV_CALL props_set(SvOwner owner, uint32_t id, SvEntity entity, uint32_t slot, SvValue value)
{
    const Prop *p;
    int32_t record;
    void *field;
    SvResult result = locate(owner, id, entity, slot, SV_PROP_SET, &p, &record);
    if (result != SV_OK)
        return result;
    if (p->type == SV_PROP_VECTOR)
        return vector_ok(p, value.v) ? p->set_vector(record, slot, value.v) : SV_INVALID;
    if (!in_range(p, value))
        return SV_INVALID;
    if (p->check && (result = p->check(record, value)) != SV_OK)
        return result;
    field = p->field(record, slot);
    if (p->field == human_despawn)
        despawn_note(record, owner);
    if (p->field == human_arm_pose)
        arms[record].owner = owner;
    if (p->field == human_walk_scale)
        walks[record].owner = owner;
    if (p->field == human_ai_friend)
        friends[record].owner = owner;
    restore_note(p, id, slot, owner, field);
    if (p->type == SV_PROP_INT)
        *(int32_t *)field = value.i;
    else
        *(float *)field = value.f;
    if (p->after)
        p->after(record);
    return SV_OK;
}

static SvResult SV_CALL props_add(SvOwner owner, uint32_t id, SvEntity entity, uint32_t slot, SvValue change)
{
    const Prop *p;
    int32_t record;
    void *field;
    SvValue sum;
    SvResult result = locate(owner, id, entity, slot, SV_PROP_ADD, &p, &record);
    if (result != SV_OK)
        return result;
    if (p->type == SV_PROP_VECTOR)
        return vector_ok(p, change.v) ? p->add_vector(record, slot, change.v) : SV_INVALID;
    field = p->field(record, slot);
    if (p->type == SV_PROP_INT) {
        int64_t total = (int64_t)*(const int32_t *)field + change.i;
        if (total < p->min || total > p->max)
            return SV_INVALID;
        sum.i = (int32_t)total;
    } else {
        if (!finite(change.f))
            return SV_INVALID;
        sum.f = *(const float *)field + change.f;
        if (!in_range(p, sum))
            return SV_INVALID;
    }
    if (p->check && (result = p->check(record, sum)) != SV_OK)
        return result;
    restore_note(p, id, slot, owner, field);
    if (p->type == SV_PROP_INT)
        *(int32_t *)field = sum.i;
    else
        *(float *)field = sum.f;
    if (p->after)
        p->after(record);
    return SV_OK;
}

void sv_props_release(SvOwner owner)
{
    uint32_t id, slot;
    int i;
    /* The arms of the humans of a stopped plugin go back to the targets of the game. */
    for (i = 0; i < SR_HUMAN_CAPACITY; ++i)
        if (arms[i].owner == owner)
            memset(&arms[i], 0, sizeof arms[i]);
    /* The humans of a stopped plugin walk at the speed of the game again. */
    for (i = 0; i < SR_HUMAN_CAPACITY; ++i)
        if (walks[i].owner == owner)
            memset(&walks[i], 0, sizeof walks[i]);
    /* The bots take the humans of a stopped plugin as targets again. */
    for (i = 0; i < SR_HUMAN_CAPACITY; ++i)
        if (friends[i].owner == owner)
            memset(&friends[i], 0, sizeof friends[i]);
    for (i = 0; i < SR_HUMAN_CAPACITY; ++i) {
        if (despawn_restore[i].owner != owner)
            continue;
        if (despawn_restore[i].reset == sv_game_reset_sequence() &&
            sv_entity_resolve(SV_ENTITY_HUMAN, despawn_restore[i].human) == i)
            sr_humans[i].despawn_timer = despawn_restore[i].first;
        memset(&despawn_restore[i], 0, sizeof despawn_restore[i]);
    }
    for (id = 1; id <= ROW_MAX; ++id) {
        const Prop *p = row_at(id);
        if (!p || !p->restore)
            continue;
        for (slot = 0; slot < p->count && slot < RESTORE_SLOTS; ++slot) {
            void *field;
            if (restore_slot[id][slot].owner != owner)
                continue;
            field = p->field(0, slot);
            if (p->type == SV_PROP_INT)
                *(int32_t *)field = restore_slot[id][slot].first.i;
            else
                *(float *)field = restore_slot[id][slot].first.f;
            restore_slot[id][slot].owner = 0;
        }
    }
}

const SvGameProps sv_game_props = {
    sizeof(SvGameProps), SV_GAME_PROPS_VERSION, props_find, props_info, props_get, props_set, props_add
};
