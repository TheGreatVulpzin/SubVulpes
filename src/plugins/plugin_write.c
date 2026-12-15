/* The game write API. Each call checks its input before it changes the game.
 *
 * A plugin runs in a callback that the host starts between ticks, so a write never meets the
 * simulation. Every operation here leaves the records it touches consistent. */
#include "plugin_host.h"
#include "plugin_entities.h"
#include "sv_game_write.h"
#include "plugin_game_internal.h"
#include "plugin_game_events.h"
#include "plugin_made.h"
#include "plugin_level.h"
#include "events.h"
#include "buildings.h"
#include "items.h"
#include "objects.h"
#include "player.h"
#include "humans.h"
#include "server.h"
#include "sr_runtime.h"
#include "sr_server.h"
#include "vectors.h"
#include <math.h>
#include <string.h>

enum { MESSAGE_MAX = 63, NAME_MAX_CHARS = 31, KICK_IDLE_TICKS = 0x4b0 };

static SvResult resolve(SvOwner owner, uint32_t kind, SvEntity entity, int32_t *index)
{
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    *index = sv_entity_resolve(kind, entity);
    return *index < 0 ? SV_NOT_FOUND : SV_OK;
}

static int finite(float value)
{
    return value == value && value - value == 0.0f;
}

/* Copies a valid text of 1 to 63 printable ASCII bytes. */
static SvResult copy_text(uint32_t kind, const char *text, char buffer[MESSAGE_MAX + 1])
{
    size_t i, length;
    if ((kind != SV_MESSAGE_SERVER && kind != SV_MESSAGE_ADMIN) || !text)
        return SV_INVALID;
    length = strnlen(text, MESSAGE_MAX + 1);
    if (!length || length > MESSAGE_MAX)
        return SV_INVALID;
    for (i = 0; i < length; ++i)
        if ((unsigned char)text[i] < 0x20 || (unsigned char)text[i] > 0x7e)
            return SV_INVALID;
    memcpy(buffer, text, length);
    buffer[length] = 0;
    return SV_OK;
}

static SvResult SV_CALL write_message(SvOwner owner, uint32_t kind, const char *text)
{
    char buffer[MESSAGE_MAX + 1];
    SvResult result;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    result = copy_text(kind, text, buffer);
    if (result != SV_OK)
        return result;
    sr_createevent_message((int)kind, buffer, -1, 0);
    return SV_OK;
}

static SvResult SV_CALL write_message_to(SvOwner owner, uint32_t kind, SvEntity player, const char *text)
{
    char buffer[MESSAGE_MAX + 1];
    int32_t index;
    SvResult result;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (!player) {
        result = copy_text(kind, text, buffer);
        if (result != SV_OK)
            return result;
        return sv_plugins_console_reply(buffer) ? SV_OK : SV_NOT_FOUND;
    }
    result = resolve(owner, SV_ENTITY_PLAYER, player, &index);
    if (result != SV_OK)
        return result;
    result = copy_text(kind, text, buffer);
    if (result != SV_OK)
        return result;
    createevent_message_to((int)kind, buffer, index);
    return SV_OK;
}

static SvResult SV_CALL write_kick(SvOwner owner, SvEntity player)
{
    int32_t index;
    int found = -1, i;
    SvResult result = resolve(owner, SV_ENTITY_PLAYER, player, &index);
    if (result != SV_OK)
        return result;
    for (i = 0; i < sr_numofconnections; ++i)
        if (sr_connections[i].player_id == index)
            found = i;
    if (found < 0)
        return SV_NOT_FOUND;
    if (sr_numofkicked >= SR_MAX_KICKEDIP)
        return SV_LIMIT;
    sr_kickedip[sr_numofkicked++] = sr_connections[found].ip;
    sr_connections[found].idle_ticks = KICK_IDLE_TICKS;
    return SV_OK;
}

static int fits(int current, int32_t amount)
{
    int64_t sum = (int64_t)current + amount;
    return sum >= INT32_MIN && sum <= INT32_MAX;
}

static SvResult SV_CALL write_add_money(SvOwner owner, SvEntity account, int32_t amount)
{
    int32_t index;
    int i;
    SvResult result = resolve(owner, SV_ENTITY_ACCOUNT, account, &index);
    if (result != SV_OK)
        return result;
    if (!fits(sr_accounts[index].money, amount))
        return SV_INVALID;
    for (i = 0; i < SR_MAX_PLAYER; ++i)
        if (sr_players[i].active && sr_players[i].account == index && !fits(sr_players[i].money, amount))
            return SV_INVALID;
    sr_accounts[index].money += amount;
    for (i = 0; i < SR_MAX_PLAYER; ++i)
        if (sr_players[i].active && sr_players[i].account == index)
            sr_players[i].money += amount;
    return SV_OK;
}

static int position_ok(SvVector p)
{
    return finite(p.x) && finite(p.y) && finite(p.z) && p.x <= SV_POSITION_LIMIT && p.x >= -SV_POSITION_LIMIT &&
        p.y <= SV_POSITION_LIMIT && p.y >= -SV_POSITION_LIMIT && p.z <= SV_POSITION_LIMIT && p.z >= -SV_POSITION_LIMIT;
}

static SvResult teleport_human(int32_t index, SvVector position)
{
    Human *hu = &sr_humans[index];
    vec3 delta;
    int k;
    if (hu->vehicle_id != -1)
        return SV_STATE;
    delta.x = position.x - hu->bones[0].pos.x;
    delta.y = position.y - hu->bones[0].pos.y;
    delta.z = position.z - hu->bones[0].pos.z;
    for (k = 0; k < 15; ++k) {
        hu->bones[k].pos.x += delta.x;
        hu->bones[k].pos.y += delta.y;
        hu->bones[k].pos.z += delta.z;
        hu->bones[k].pos_prev = hu->bones[k].pos;
    }
    hu->pos = hu->bones[0].pos;
    return SV_OK;
}

static SvResult teleport_object(int32_t index, SvVector position)
{
    const Object *ob = &sr_objects[index];
    vec3 delta;
    if (ob->type >= 12)
        return SV_DENIED;
    delta.x = position.x - ob->pos.x;
    delta.y = position.y - ob->pos.y;
    delta.z = position.z - ob->pos.z;
    return object_translate(index, &delta) ? SV_FAILED : SV_OK;
}

static SvResult teleport_item(int32_t index, SvVector position)
{
    const Item *it = &sr_items[index];
    vec3 delta;
    if (it->parent_human != -1 || it->parent_item != -1)
        return SV_STATE;
    delta.x = position.x - it->pos.x;
    delta.y = position.y - it->pos.y;
    delta.z = position.z - it->pos.z;
    return item_translate(index, &delta) ? SV_FAILED : SV_OK;
}

static SvResult SV_CALL write_teleport(SvOwner owner, SvEntity entity, SvVector position)
{
    int32_t index;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if ((index = sv_entity_resolve(SV_ENTITY_HUMAN, entity)) >= 0) {
        if (!position_ok(position))
            return SV_INVALID;
        return teleport_human(index, position);
    }
    if ((index = sv_entity_resolve(SV_ENTITY_OBJECT, entity)) >= 0) {
        if (!position_ok(position))
            return SV_INVALID;
        return teleport_object(index, position);
    }
    if ((index = sv_entity_resolve(SV_ENTITY_ITEM, entity)) >= 0) {
        if (!position_ok(position))
            return SV_INVALID;
        return teleport_item(index, position);
    }
    return SV_NOT_FOUND;
}

static SvResult SV_CALL write_looks(SvOwner owner, SvEntity player, const int32_t *looks)
{
    static const int32_t highest[SV_LOOK_COUNT] = { 2, 7, 3, 1, 1 };
    int32_t index;
    int i, human;
    SvResult result = resolve(owner, SV_ENTITY_PLAYER, player, &index);
    if (result != SV_OK)
        return result;
    if (!looks)
        return SV_INVALID;
    for (i = 0; i < SV_LOOK_COUNT; ++i)
        if (looks[i] < 0 || looks[i] > highest[i])
            return SV_INVALID;
    sr_players[index].look_a = looks[0];
    sr_players[index].look_b = looks[1];
    sr_players[index].look_c = looks[2];
    sr_players[index].look_d = looks[3];
    sr_players[index].look_e = looks[4];
    human = sr_players[index].human_id;
    if (human >= 0) {
        sr_humans[human].look_a = looks[0];
        sr_humans[human].look_b = looks[1];
        sr_humans[human].look_c = looks[2];
        sr_humans[human].look_d = looks[3];
        sr_humans[human].look_e = looks[4];
    }
    createevent_updateplayer(index);
    if (human >= 0)
        createevent_updatehuman(human, index);
    return SV_OK;
}

static SvResult SV_CALL write_item_create(SvOwner owner, uint32_t type, SvVector position, SvEntity *item)
{
    static const vec3 rotation[3] = { {1, 0, 0}, {0, 1, 0}, {0, 0, 1} };
    vec3 at;
    uint32_t index;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (type >= SV_ITEM_TYPE_COUNT || type == ITEM_NEWSPAPER || !item || !position_ok(position))
        return SV_INVALID;
    if (!sv_made_room())
        return SV_LIMIT;
    at.x = position.x;
    at.y = position.y;
    at.z = position.z;
    index = createitem((int)type, &at, NULL, rotation);
    if (index >= SR_ITEM_CAPACITY)
        return SV_LIMIT;
    *item = sv_entity_at(SV_ENTITY_ITEM, (int32_t)index);
    sv_made_add(owner, SV_ENTITY_ITEM, *item);
    return SV_OK;
}

static SvResult SV_CALL write_item_remove(SvOwner owner, SvEntity item)
{
    int32_t index;
    SvResult result = resolve(owner, SV_ENTITY_ITEM, item, &index);
    if (result != SV_OK)
        return result;
    sr_items[index].time_to_live = 0;
    return SV_OK;
}

static SvResult SV_CALL write_item_equip(SvOwner owner, SvEntity item, SvEntity human, uint32_t slot)
{
    int32_t item_index, human_index;
    SvResult result = resolve(owner, SV_ENTITY_ITEM, item, &item_index);
    if (result != SV_OK)
        return result;
    result = resolve(owner, SV_ENTITY_HUMAN, human, &human_index);
    if (result != SV_OK)
        return result;
    if (slot >= SV_ITEM_SLOT_COUNT)
        return SV_INVALID;
    return linkitem((uint32_t)item_index, UINT32_MAX, human_index, (int)slot) ? SV_OK : SV_CONFLICT;
}

/* 1 when "ancestor" is the item or one of the parents of the item. */
static int in_chain(int32_t item, int32_t ancestor)
{
    int depth;
    for (depth = 0; item != -1; ++depth) {
        if (item == ancestor || depth >= SR_ITEM_CAPACITY)
            return 1;
        item = sr_items[item].parent_item;
    }
    return 0;
}

static SvResult SV_CALL write_item_attach(SvOwner owner, SvEntity parent, SvEntity child)
{
    int32_t parent_index, child_index;
    SvResult result = resolve(owner, SV_ENTITY_ITEM, parent, &parent_index);
    if (result != SV_OK)
        return result;
    result = resolve(owner, SV_ENTITY_ITEM, child, &child_index);
    if (result != SV_OK)
        return result;
    if (parent_index == child_index)
        return SV_INVALID;
    /* linkitem does not remove the child from an old parent item, so refuse that case. */
    if (sr_items[child_index].parent_item != -1 || in_chain(parent_index, child_index))
        return SV_CONFLICT;
    return linkitem((uint32_t)parent_index, (uint32_t)child_index, -1, 0) ? SV_OK : SV_CONFLICT;
}

static SvResult SV_CALL write_item_detach(SvOwner owner, SvEntity item)
{
    int32_t index;
    SvResult result = resolve(owner, SV_ENTITY_ITEM, item, &index);
    if (result != SV_OK)
        return result;
    return linkitem((uint32_t)index, UINT32_MAX, -1, 0) ? SV_OK : SV_STATE;
}

static SvResult SV_CALL write_object_create(SvOwner owner, uint32_t type, SvVector position, float yaw, int32_t color,
    SvEntity *object)
{
    vec3 at, rotation[3];
    int index;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (type >= SV_OBJECT_TYPE_COUNT || color < 0 || color > SV_OBJECT_COLOR_MAX || !object || !position_ok(position) ||
        !finite(yaw))
        return SV_INVALID;
    if (!sv_made_room())
        return SV_LIMIT;
    at.x = position.x;
    at.y = position.y;
    at.z = position.z;
    resetorientation(rotation);
    rotateorientation(rotation, &rotation[1], yaw);
    index = createobject((int)type, &at, NULL, rotation, color);
    if (index < 0)
        return SV_LIMIT;
    *object = sv_entity_at(SV_ENTITY_OBJECT, index);
    sv_made_add(owner, SV_ENTITY_OBJECT, *object);
    return SV_OK;
}

static SvResult SV_CALL write_object_remove(SvOwner owner, SvEntity object)
{
    int32_t index;
    SvResult result = resolve(owner, SV_ENTITY_OBJECT, object, &index);
    if (result != SV_OK)
        return result;
    if (sr_objects[index].type >= SV_OBJECT_TYPE_COUNT)
        return SV_DENIED;
    sr_objects[index].time_to_live = 0;
    return SV_OK;
}

/* A name of 0 to 31 printable ASCII bytes. The player record keeps 31 characters and a zero. */
static SvResult name_check(const char *name)
{
    size_t i, length;
    if (!name)
        return SV_INVALID;
    length = strnlen(name, NAME_MAX_CHARS + 1);
    if (length > NAME_MAX_CHARS)
        return SV_INVALID;
    for (i = 0; i < length; ++i)
        if ((unsigned char)name[i] < 0x20 || (unsigned char)name[i] > 0x7e)
            return SV_INVALID;
    return SV_OK;
}

static SvResult SV_CALL write_npc_create(SvOwner owner, SvVector position, float yaw, const char *name, SvEntity *player,
    SvEntity *human)
{
    vec3 at, rotation[3];
    int p, h;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (!player || !human || !position_ok(position) || !finite(yaw) || (name && name_check(name) != SV_OK))
        return SV_INVALID;
    if (!sv_made_room())
        return SV_LIMIT;
    at.x = position.x;
    at.y = position.y;
    at.z = position.z;
    p = createplayer();
    if (p < 0)
        return SV_LIMIT;
    strcpy(sr_players[p].name, name ? name : "NPC");
    sr_players[p].team = 6;
    sr_players[p].is_bot = 1;
    createevent_updateplayer(p);
    resetorientation(rotation);
    rotateorientation(rotation, &rotation[1], yaw);
    h = createhuman(&at.x, &rotation[0].x, p);
    if (h < 0) {
        deleteplayer(p);
        return SV_LIMIT;
    }
    /* The game sets the position of a human at its first tick. Set it now so that a read sees the place. */
    sr_humans[h].pos = sr_humans[h].bones[0].pos;
    sr_players[p].yaw = yaw;
    sr_players[p].human_id = h;
    createevent_updateplayer(p);
    *player = sv_entity_at(SV_ENTITY_PLAYER, p);
    *human = sv_entity_at(SV_ENTITY_HUMAN, h);
    sv_made_add(owner, SV_ENTITY_PLAYER, *player);
    return SV_OK;
}

static SvResult SV_CALL write_npc_remove(SvOwner owner, SvEntity player)
{
    int32_t index;
    SvResult result = resolve(owner, SV_ENTITY_PLAYER, player, &index);
    if (result != SV_OK)
        return result;
    if (!sr_players[index].is_bot)
        return SV_DENIED;
    /* A nonzero time in the past ends the bot in the next world logic pass. */
    sr_players[index].despawn_time = -1;
    return SV_OK;
}

/* The body of a real player or an orphan body. The game function ends the record and posts the event. The vehicle seat and
 * the update of the player are not part of it, so they are done here. */
static SvResult SV_CALL write_human_remove(SvOwner owner, SvEntity human)
{
    int32_t index;
    int player;
    Human *hu;
    SvResult result = resolve(owner, SV_ENTITY_HUMAN, human, &index);
    if (result != SV_OK)
        return result;
    hu = &sr_humans[index];
    player = hu->player_id;
    if (player >= 0 && (player >= SR_MAX_PLAYER || !sr_players[player].active))
        return SV_STATE;
    if (player >= 0 && sr_players[player].is_bot)
        return SV_DENIED;
    if (hu->vehicle_id != -1) {
        if (hu->vehicle_id < 0 || hu->vehicle_id >= SR_OBJECT_CAPACITY || !sr_objects[hu->vehicle_id].active)
            return SV_STATE;
        human_leavevehicle(index);
    }
    deletehuman((uint32_t)index);
    if (player >= 0)
        createevent_updateplayer(player);
    return SV_OK;
}

static SvResult SV_CALL write_vehicle_exit(SvOwner owner, SvEntity human, int32_t stop)
{
    int32_t index;
    Human *hu;
    int k;
    SvResult result = resolve(owner, SV_ENTITY_HUMAN, human, &index);
    if (result != SV_OK)
        return result;
    if (stop != 0 && stop != 1)
        return SV_INVALID;
    hu = &sr_humans[index];
    if (hu->vehicle_id < 0 || hu->vehicle_id >= SR_OBJECT_CAPACITY || !sr_objects[hu->vehicle_id].active)
        return SV_STATE;
    human_leavevehicle(index);
    if (stop)
        for (k = 0; k < 15; ++k)
            hu->bones[k].vel.x = hu->bones[k].vel.y = hu->bones[k].vel.z = 0.0f;
    return SV_OK;
}

static SvResult SV_CALL write_sound(SvOwner owner, uint32_t index, SvVector position, float volume, float pitch)
{
    vec3 at;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (index >= (uint32_t)sr_data_soundlist.num_sounds || !position_ok(position) || !finite(volume) || !finite(pitch) ||
        volume < 0.0f || volume > SV_SOUND_VOLUME_MAX || pitch < SV_SOUND_PITCH_MIN || pitch > SV_SOUND_PITCH_MAX)
        return SV_INVALID;
    at.x = position.x;
    at.y = position.y;
    at.z = position.z;
    createevent_sound((int)index, &at, volume, pitch);
    return SV_OK;
}

static SvResult SV_CALL write_vehicle_enter(SvOwner owner, SvEntity human, SvEntity vehicle, int32_t seat)
{
    int32_t hi, oi;
    Human *hu;
    const Object *ob;
    int other;
    SvResult result = resolve(owner, SV_ENTITY_HUMAN, human, &hi);
    if (result != SV_OK)
        return result;
    oi = sv_entity_resolve(SV_ENTITY_OBJECT, vehicle);
    if (oi < 0)
        return SV_NOT_FOUND;
    hu = &sr_humans[hi];
    ob = &sr_objects[oi];
    if (ob->type >= 12)
        return SV_DENIED;
    if (ob->num_seats < 0 || ob->num_seats > 7)
        return SV_FAILED;
    if (seat < 0 || seat >= ob->num_seats)
        return SV_INVALID;
    if (hu->vehicle_id != -1 || hu->health < 1)
        return SV_STATE;
    for (other = 0; other < SR_HUMAN_CAPACITY; ++other)
        if (sr_humans[other].active && sr_humans[other].vehicle_id == oi && sr_humans[other].vehicle_seat == seat)
            return SV_CONFLICT;
    hu->vehicle_id = oi;
    hu->vehicle_seat = seat;
    sv_game_event_vehicle(hi, oi, seat, 1);
    return SV_OK;
}

static SvResult SV_CALL write_set_name(SvOwner owner, SvEntity player, const char *name)
{
    int32_t index;
    SvResult result = resolve(owner, SV_ENTITY_PLAYER, player, &index);
    if (result != SV_OK)
        return result;
    if (name_check(name) != SV_OK)
        return SV_INVALID;
    strcpy(sr_players[index].name, name);
    createevent_updateplayer(index);
    return SV_OK;
}

static SvResult SV_CALL write_speak(SvOwner owner, SvEntity human, const char *text, int32_t range)
{
    char buffer[MESSAGE_MAX + 1];
    int32_t index;
    SvResult result = resolve(owner, SV_ENTITY_HUMAN, human, &index);
    if (result != SV_OK)
        return result;
    if (range < 0 || range > 2)
        return SV_INVALID;
    result = copy_text(SV_MESSAGE_SERVER, text, buffer);
    if (result != SV_OK)
        return result;
    if (sr_humans[index].health < 1)
        return SV_STATE;
    sr_createevent_message(1, buffer, index, range);
    return SV_OK;
}

static SvResult SV_CALL write_bullet(SvOwner owner, uint32_t type, SvVector position, SvVector velocity, SvEntity weapon)
{
    int32_t item;
    vec3 at, v;
    double length2;
    SvResult result = resolve(owner, SV_ENTITY_ITEM, weapon, &item);
    if (result != SV_OK)
        return result;
    if (type >= 4 || !position_ok(position) || !finite(velocity.x) || !finite(velocity.y) || !finite(velocity.z))
        return SV_INVALID;
    length2 = (double)velocity.x * velocity.x + (double)velocity.y * velocity.y + (double)velocity.z * velocity.z;
    if (length2 > (double)SV_BULLET_SPEED_MAX * SV_BULLET_SPEED_MAX)
        return SV_INVALID;
    at.x = position.x;
    at.y = position.y;
    at.z = position.z;
    v.x = velocity.x;
    v.y = velocity.y;
    v.z = velocity.z;
    createevent_bullet((int)type, &at, &v, item);
    return SV_OK;
}

static SvResult SV_CALL write_bullet_hit(SvOwner owner, uint32_t kind, SvVector position, SvVector normal)
{
    vec3 at, n;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (kind >= 4 || !position_ok(position) || !finite(normal.x) || !finite(normal.y) || !finite(normal.z) ||
        fabsf(normal.x) > 4.0f || fabsf(normal.y) > 4.0f || fabsf(normal.z) > 4.0f)
        return SV_INVALID;
    at.x = position.x;
    at.y = position.y;
    at.z = position.z;
    n.x = normal.x;
    n.y = normal.y;
    n.z = normal.z;
    createevent_bullethit(0, (int)kind, &at, &n);
    return SV_OK;
}

static SvResult SV_CALL write_headline(SvOwner owner, uint32_t index, const char *text)
{
    size_t i, length;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (!text || index > SV_HEADLINE_COUNT_MAX)
        return SV_INVALID;
    length = strnlen(text, SV_HEADLINE_TEXT_MAX + 1);
    for (i = 0; i < length; ++i)
        if ((unsigned char)text[i] < 0x20 || (unsigned char)text[i] > 0x7e)
            return SV_INVALID;
    switch (newspaper_set_line((int)index, text)) {
    case NEWS_OK:
        return SV_OK;
    case NEWS_FULL:
        return SV_LIMIT;
    default:
        return SV_INVALID;
    }
}

static SvResult SV_CALL write_disown(SvOwner owner, SvEntity entity)
{
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    return sv_made_disown(owner, entity);
}

static SvResult kicked_context(SvOwner owner)
{
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    if (!sv_plugins_has_capability(owner, SV_CAP_NETWORK))
        return SV_DENIED;
    if (sr_numofkicked < 0 || sr_numofkicked > SR_MAX_KICKEDIP)
        return SV_FAILED;
    return SV_OK;
}

static SvResult SV_CALL write_kicked_count(SvOwner owner, uint32_t *count)
{
    SvResult result = kicked_context(owner);
    if (result != SV_OK)
        return result;
    if (!count)
        return SV_INVALID;
    *count = (uint32_t)sr_numofkicked;
    return SV_OK;
}

static SvResult SV_CALL write_kicked_remove(SvOwner owner, const uint8_t address[4])
{
    int i, used, kept = 0;
    uint32_t ip;
    SvResult result = kicked_context(owner);
    if (result != SV_OK)
        return result;
    if (!address)
        return SV_INVALID;
    ip = (uint32_t)address[0] << 24 | (uint32_t)address[1] << 16 |
        (uint32_t)address[2] << 8 | address[3];
    used = sr_numofkicked;
    for (i = 0; i < used; ++i)
        if (sr_kickedip[i] != ip)
            sr_kickedip[kept++] = sr_kickedip[i];
    if (kept == used)
        return SV_NOT_FOUND;
    sr_numofkicked = kept;
    return SV_OK;
}

static SvResult SV_CALL write_kicked_clear(SvOwner owner)
{
    SvResult result = kicked_context(owner);
    if (result != SV_OK)
        return result;
    sr_numofkicked = 0;
    return SV_OK;
}

const SvGameWrite sv_game_write = {
    sizeof(SvGameWrite), SV_GAME_WRITE_VERSION, write_message, write_kick, write_add_money,
    write_teleport, write_looks, write_message_to,
    write_item_create, write_item_remove, write_item_equip, write_item_attach, write_item_detach,
    write_object_create, write_object_remove, write_npc_create, write_npc_remove,
    write_vehicle_exit, write_sound, write_headline, write_vehicle_enter, write_set_name, write_speak, write_bullet, write_bullet_hit,
    write_disown, sv_game_request_reset, write_kicked_count, write_kicked_remove, write_kicked_clear, sv_level_block_set,
    write_human_remove, sv_input_lock_set, sv_voice_route, sv_train_speed, sv_train_create, sv_train_remove, sv_voice_play, sv_voice_stop,
    sv_input_override_set, sv_input_override_state
};
