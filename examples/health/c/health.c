/* The health commands in C: /heal, /kill and /imortal. The Lua version in ../lua/main.lua does the same, and one scenario
 * (../health.svtest) passes for both. Each command takes an optional player name. Without a name it acts on the caller. */
#include <stdio.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_game_read.h"
#include "sv_game_props.h"

#define MAX_PLAYERS 16
#define HEALTH_FULL 100
#define HEALTH_DEAD (-5)

static const SvHost *host;
static const SvGameRead *read_api;
static const SvGameProps *props_api;
static uint32_t health_prop, bleeding_prop, stun_prop;
static int props_found;
/* The players that /imortal protects. A zero entity is a free slot. */
static SvEntity immortal[MAX_PLAYERS];

/* The game is not ready while the plugin starts, so the property ids come with the first use. */
static SvResult find_props(SvOwner owner)
{
    SvResult result;
    if (props_found)
        return SV_OK;
    result = props_api->find(owner, "human.health", &health_prop);
    if (result == SV_OK)
        result = props_api->find(owner, "human.bleeding", &bleeding_prop);
    if (result == SV_OK)
        result = props_api->find(owner, "human.stun", &stun_prop);
    props_found = result == SV_OK;
    return result;
}

static SvResult set_prop(SvOwner owner, uint32_t id, SvEntity human, int32_t value)
{
    SvValue v;
    v.i = value;
    return props_api->set(owner, id, human, 0, v);
}

/* Finds the target of a command: the player with this name, or the caller when the name is empty. */
static SvResult find_target(SvOwner owner, uint64_t actor, const char *name, SvPlayerState *out)
{
    SvEntity list[64];
    uint32_t count = 0, next = 0, i;
    if (!*name)
        return actor ? read_api->player(owner, actor, out) : SV_INVALID;
    if (read_api->entities(owner, SV_ENTITY_PLAYER, 0, list, 64, &count, &next) != SV_OK)
        return SV_FAILED;
    for (i = 0; i < count; ++i) {
        out->size = sizeof *out;
        if (read_api->player(owner, list[i], out) == SV_OK && !strcmp(out->name, name))
            return SV_OK;
    }
    return SV_NOT_FOUND;
}

/* The argument is one name. Spaces around it do not count. */
static void read_name(const char *arguments, char *name, size_t size)
{
    size_t length;
    while (*arguments == ' ')
        ++arguments;
    length = strlen(arguments);
    while (length && arguments[length - 1] == ' ')
        --length;
    if (length >= size)
        length = size - 1;
    memcpy(name, arguments, length);
    name[length] = 0;
}

static SvResult line(SvOwner owner, const char *format, const char *name)
{
    char text[96];
    snprintf(text, sizeof text, format, name);
    return host->log(owner, text);
}

/* Runs one command. The result of the action is SV_OK, or the code of the call that failed. */
static SvResult act(SvOwner owner, uint64_t actor, const char *arguments, int kind)
{
    SvPlayerState player;
    char name[32];
    SvResult result;
    int i, slot = -1;
    memset(&player, 0, sizeof player);
    player.size = sizeof player;
    read_name(arguments, name, sizeof name);
    result = find_props(owner);
    if (result != SV_OK)
        return result;
    result = find_target(owner, actor, name, &player);
    if (result == SV_NOT_FOUND)
        return line(owner, "No player named %s.", name);
    if (result != SV_OK)
        return result;
    if (!player.human)
        return line(owner, "%s has no body.", player.name);
    if (kind == 0) {
        result = set_prop(owner, health_prop, player.human, HEALTH_FULL);
        if (result == SV_OK)
            result = set_prop(owner, bleeding_prop, player.human, 0);
        if (result == SV_OK)
            result = set_prop(owner, stun_prop, player.human, 0);
        return result == SV_OK ? line(owner, "Healed %s.", player.name) : result;
    }
    if (kind == 1) {
        result = set_prop(owner, health_prop, player.human, HEALTH_DEAD);
        if (result == SV_OK)
            result = set_prop(owner, bleeding_prop, player.human, 1);
        return result == SV_OK ? line(owner, "Killed %s.", player.name) : result;
    }
    for (i = 0; i < MAX_PLAYERS; ++i) {
        if (immortal[i] == player.entity)
            slot = i;
    }
    if (slot >= 0) {
        immortal[slot] = 0;
        return line(owner, "%s is no longer immortal.", player.name);
    }
    for (i = 0; i < MAX_PLAYERS && slot < 0; ++i) {
        if (!immortal[i])
            slot = i;
    }
    if (slot < 0)
        return line(owner, "Too many immortal players for %s.", player.name);
    immortal[slot] = player.entity;
    result = set_prop(owner, health_prop, player.human, HEALTH_FULL);
    return result == SV_OK ? line(owner, "%s is now immortal.", player.name) : result;
}

static SvResult SV_CALL heal_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    return act(owner, actor, arguments, 0);
}

static SvResult SV_CALL kill_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    return act(owner, actor, arguments, 1);
}

static SvResult SV_CALL immortal_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    return act(owner, actor, arguments, 2);
}

/* Each tick an immortal player gets full health. A player that left is forgotten. */
static SvResult SV_CALL on_event(SvOwner owner, const SvEvent *event)
{
    int i;
    (void)event;
    for (i = 0; i < MAX_PLAYERS; ++i) {
        SvPlayerState player;
        if (!immortal[i])
            continue;
        memset(&player, 0, sizeof player);
        player.size = sizeof player;
        if (read_api->player(owner, immortal[i], &player) != SV_OK) {
            immortal[i] = 0;
            continue;
        }
        if (player.human)
            set_prop(owner, health_prop, player.human, HEALTH_FULL);
    }
    return SV_OK;
}

static SvResult SV_CALL enable(const SvHost *h, SvOwner owner)
{
    SvResult result;
    if (h->abi != SV_PLUGIN_ABI || h->size < SV_HOST_V1_SIZE)
        return SV_INCOMPATIBLE;
    host = h;
    memset(immortal, 0, sizeof immortal);
    props_found = 0;
    result = h->get_api(owner, SV_API_GAME_READ, SV_GAME_READ_VERSION, (const void **)&read_api);
    if (result == SV_OK)
        result = h->get_api(owner, SV_API_GAME_PROPS, SV_GAME_PROPS_VERSION, (const void **)&props_api);
    if (result == SV_OK)
        result = h->command(owner, "heal", SV_COMMAND_ADMIN, heal_command);
    if (result == SV_OK)
        result = h->command(owner, "kill", SV_COMMAND_ADMIN, kill_command);
    if (result == SV_OK)
        result = h->command(owner, "imortal", SV_COMMAND_ADMIN, immortal_command);
    if (result == SV_OK)
        result = h->subscribe(owner, SV_EVENT_TICK, on_event);
    return result;
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "example.health");
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
