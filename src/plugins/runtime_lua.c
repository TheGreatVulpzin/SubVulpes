/* The Lua adapter. A Lua plugin runs inside its own Lua state, with a memory cap and an instruction cap for each call, and with no
 * access to the files, the clock, the network or the process. The script reaches the server only through the table "sv". */
#include "runtime.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sv_config.h"
#include "sv_game_ai.h"
#include "sv_game_economy.h"
#include "sv_game_engine.h"
#include "sv_game_mission.h"
#include "sv_game_props.h"
#include "sv_game_read.h"
#include "sv_game_settings.h"
#include "sv_game_shop.h"
#include "sv_game_storage.h"
#include "sv_game_write.h"
#include "sv_lua_bridge.h"
#include "sv_plugins_api.h"
#include "sv_server.h"

#ifndef SV_HAVE_LUA

int sv_lua_available(void)
{
    return 0;
}

SvResult sv_lua_load(SvModule *module)
{
    strcpy(module->reason, "This server has no Lua runtime.");
    return SV_INCOMPATIBLE;
}

void sv_lua_unload(SvModule *module)
{
    (void)module;
}

int sv_lua_check(const char *path, char *problem, size_t size)
{
    (void)path;
    snprintf(problem, size, "This server has no Lua runtime.");
    return 0;
}

#else /* SV_HAVE_LUA */

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#define HOOK_STEP 250
/* The work that a call may do is a number of instructions. One instruction is about 13 ns. The wall clock limit is the same
 * budget at 4000 instructions for each millisecond. It catches the slow things that the instruction count cannot see, such as
 * the comparison of two long strings. */
#define INSTRUCTIONS_PER_MS 4000
#define IDLE_BUDGET 0x3fffffff
#define ALLOCATION_UNIT 128
#define LOG_LINE_MAX 400
#define ERROR_WINDOW_MS 60000u
#define REASON_MAX 95
#define SV_LUA_API_MAX 32
#define LIST_MAX 4096

typedef struct {
    char *text;
    size_t length;
} Script;

typedef struct {
    const char *name;
    uint32_t kind;
    uint64_t bit;
    long budget;   /* Instructions for one call. A damage decision runs inside the simulation, so it gets a small budget. */
} EventDef;

#define DAMAGE_INSTRUCTIONS 5000

/* The events that a script can ask for. The record of each one is in sv_game_events.h and the headers of the API. A numbered
 * event (account_save and the ones after it) has a kind and a bit that come from its number. */
static const EventDef events[] = {
    { "tick", SV_EVENT_TICK, SV_EVENT_TICK, SV_LUA_CALL_INSTRUCTIONS },
    { "stop", SV_EVENT_STOP, SV_EVENT_STOP, SV_LUA_CALL_INSTRUCTIONS },
    { "lost", SV_EVENT_LOST, SV_EVENT_LOST, SV_LUA_CALL_INSTRUCTIONS },
    { "spawn", SV_EVENT_SPAWN, SV_EVENT_SPAWN, SV_LUA_CALL_INSTRUCTIONS },
    { "death", SV_EVENT_DEATH, SV_EVENT_DEATH, SV_LUA_CALL_INSTRUCTIONS },
    { "leave", SV_EVENT_LEAVE, SV_EVENT_LEAVE, SV_LUA_CALL_INSTRUCTIONS },
    { "chat", SV_EVENT_CHAT, SV_EVENT_CHAT, SV_LUA_CALL_INSTRUCTIONS },
    { "join", SV_EVENT_JOIN, SV_EVENT_JOIN, SV_LUA_CALL_INSTRUCTIONS },
    { "phone_digit", SV_EVENT_PHONE_DIGIT, SV_EVENT_PHONE_DIGIT, SV_LUA_CALL_INSTRUCTIONS },
    { "phone_call", SV_EVENT_PHONE_CALL, SV_EVENT_PHONE_CALL, SV_LUA_CALL_INSTRUCTIONS },
    { "damage", SV_EVENT_DAMAGE, SV_EVENT_DAMAGE, DAMAGE_INSTRUCTIONS },
    { "config", SV_EVENT_CONFIG, SV_EVENT_CONFIG, SV_LUA_CALL_INSTRUCTIONS },
    { "round", SV_EVENT_ROUND, SV_EVENT_ROUND, SV_LUA_CALL_INSTRUCTIONS },
    { "vehicle", SV_EVENT_VEHICLE, SV_EVENT_VEHICLE, SV_LUA_CALL_INSTRUCTIONS },
    { "shot", SV_EVENT_SHOT, SV_EVENT_SHOT, SV_LUA_CALL_INSTRUCTIONS },
    { "object_gone", SV_EVENT_OBJECT_GONE, SV_EVENT_OBJECT_GONE, SV_LUA_CALL_INSTRUCTIONS },
    { "item", SV_EVENT_ITEM, SV_EVENT_ITEM, SV_LUA_CALL_INSTRUCTIONS },
    { "setting", SV_EVENT_SETTING, SV_EVENT_SETTING, SV_LUA_CALL_INSTRUCTIONS },
    { "account_save", SV_EVENT_ACCOUNT_SAVE, SV_EVENT_EXT_BIT(0), SV_LUA_CALL_INSTRUCTIONS },
    { "core_command", SV_EVENT_CORE_COMMAND, SV_EVENT_EXT_BIT(2), SV_LUA_CALL_INSTRUCTIONS },
    { "admin_login", SV_EVENT_ADMIN_LOGIN, SV_EVENT_EXT_BIT(3), SV_LUA_CALL_INSTRUCTIONS },
    { "admin_success", SV_EVENT_ADMIN_SUCCESS, SV_EVENT_EXT_BIT(4), SV_LUA_CALL_INSTRUCTIONS },
};
#define EVENT_COUNT (sizeof events / sizeof events[0])

typedef struct {
    lua_State *state;
    const SvHost *host;
    SvOwner owner;
    /* The owner that host calls use. It is the owner of the plugin, except in a service call that another plugin made: the host
     * rule is that a function of a service runs with the owner of its caller. */
    SvOwner host_owner;
    SvOwner api_owner;   /* The owner that the API tables in "api" were taken for. */
    int busy;            /* More than 0 while a call runs in this state. A service call into a busy state is refused. */
    size_t used;
    unsigned errors;
    uint64_t error_start;
    int dead;
    unsigned command_count;
    int command_ref[SV_LUA_COMMAND_MAX];
    int handler_ref[EVENT_COUNT];
    int timer_ref[SV_TIMER_MAX];
    unsigned char timer_every[SV_TIMER_MAX];
    uint64_t mask;
    /* The API tables that the script asked for. The host gives a table only to a plugin with the capability. */
    const void *api[SV_LUA_API_MAX];
} LuaPlugin;

static LuaPlugin plugins[SV_PLUGIN_MAX];

static LuaPlugin *plugin_of(SvOwner owner)
{
    if (owner < 1 || owner > SV_PLUGIN_MAX)
        return NULL;
    return plugins[owner - 1].state ? &plugins[owner - 1] : NULL;
}

/* ------------------------------------------------------------ memory and instruction caps */

/* What is left for the call that runs now. The string library of the Lua that the build fetches spends from it too (the pattern
 * matcher, see tools/sdk/fetch_runtimes.py). Outside a call it holds a large number, and nothing charges it. A script that
 * goes past it gets the error "work limit", and a pcall of the script cannot hide it: see guarded. */
long sv_lua_budget = IDLE_BUDGET;
static int in_call;
static long long deadline_ticks;
static long long ticks_per_ms;

static long long clock_ticks(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

static void *allocate(void *user, void *pointer, size_t old, size_t size)
{
    LuaPlugin *plugin = user;
    void *next;
    if (!pointer)
        old = 0;
    if (!size) {
        free(pointer);
        plugin->used -= old;
        return NULL;
    }
    if (size > SV_LUA_MEMORY_LIMIT - (plugin->used - old))
        return NULL;
    /* A big allocation is work: Lua fills it. A call that has no work left gets no more memory. */
    if (in_call && size > old) {
        long cost = (long)((size - old + ALLOCATION_UNIT - 1) / ALLOCATION_UNIT);
        if (cost > sv_lua_budget) {
            sv_lua_budget = 0;
            return NULL;
        }
        sv_lua_budget -= cost;
    }
    next = realloc(pointer, size);
    if (next)
        plugin->used = plugin->used - old + size;
    return next;
}

static void count_hook(lua_State *state, lua_Debug *debug)
{
    (void)debug;
    sv_lua_budget -= HOOK_STEP;
    if (sv_lua_budget > 0 && clock_ticks() > deadline_ticks)
        sv_lua_budget = 0;
    if (sv_lua_budget <= 0)
        luaL_error(state, "work limit");
}

/* A text for the log: no control character, and a length limit. */
static void clean_text(const char *text, char *out, size_t size)
{
    size_t i;
    for (i = 0; i + 1 < size && text[i]; ++i)
        out[i] = (unsigned char)text[i] < 32 || text[i] == 127 ? ' ' : text[i];
    out[i] = 0;
}

/* Runs the function on the stack with its arguments. It returns 1 when it worked, with the results on the stack. A failure
 * is logged and counted, and the stack is clean. */
static unsigned callback_epoch;

static int protected_call(LuaPlugin *plugin, int arguments, int results, long budget)
{
    char text[LOG_LINE_MAX];
    const char *message;
    int status, exhausted;
    long saved_budget = sv_lua_budget;
    long long saved_deadline = deadline_ticks;
    int saved_in_call = in_call;
    if (!ticks_per_ms) {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        ticks_per_ms = frequency.QuadPart / 1000;
        if (ticks_per_ms < 1)
            ticks_per_ms = 1;
    }
    sv_lua_budget = budget;
    deadline_ticks = clock_ticks() + (long long)(budget / INSTRUCTIONS_PER_MS + 1) * ticks_per_ms;
    if (!saved_in_call && !++callback_epoch)
        ++callback_epoch;
    in_call = 1;
    ++plugin->busy;
    status = lua_pcall(plugin->state, arguments, results, 0);
    --plugin->busy;
    exhausted = sv_lua_budget <= 0;
    sv_lua_budget = saved_budget;
    deadline_ticks = saved_deadline;
    in_call = saved_in_call;
    if (status == LUA_OK)
        return 1;
    message = exhausted ? "work limit" : lua_tostring(plugin->state, -1);
    clean_text(message ? message : "(the error is not a text)", text, sizeof text);
    sv_warn("[%s] %s", sv_plugins_module_id(plugin->owner), text);
    lua_pop(plugin->state, 1);
    {
        uint64_t now = GetTickCount64();
        if (!plugin->errors || now - plugin->error_start > ERROR_WINDOW_MS) {
            plugin->errors = 0;
            plugin->error_start = now;
        }
        if (++plugin->errors >= SV_LUA_ERROR_LIMIT && !plugin->dead) {
            plugin->dead = 1;
            sv_error("[%s] Too many errors in one minute. The plugin stops", sv_plugins_module_id(plugin->owner));
        }
    }
    return 0;
}

/* ------------------------------------------------------------ the sv table */

static LuaPlugin *self(lua_State *state)
{
    return *(LuaPlugin **)lua_getextraspace(state);
}

/* ------------------------------------------------------------ the API tables */

/* The helpers of the generated code (runtime_lua_api.inc) and of the hand written code (runtime_lua_manual.inc). A value that
 * is not valid is a Lua error: the script has a bug, and the call goes no further. */

static lua_Integer arg_integer(lua_State *L, int index, lua_Integer low, lua_Integer high)
{
    lua_Integer value = luaL_checkinteger(L, index);
    if (value < low || value > high)
        luaL_error(L, "the number %I is out of range", value);
    return value;
}

static float arg_float(lua_State *L, int index)
{
    lua_Number value = luaL_checknumber(L, index);
    if (!isfinite(value) || value > 3.0e38 || value < -3.0e38)
        luaL_error(L, "a number must be finite and fit in a float");
    return (float)value;
}

/* A text without a zero byte. The host reads it as a C string. */
static const char *arg_string(lua_State *L, int index)
{
    size_t length;
    const char *text = luaL_checklstring(L, index, &length);
    if (length > 4096 || memchr(text, 0, length))
        luaL_error(L, "a text must have at most 4096 bytes and no zero byte");
    return text;
}

/* A text field of a record. The table that holds the text keeps it alive during the call. A number is not a text here: Lua would
 * make a new string for it, and nothing would hold that string. */
static const char *field_text(lua_State *L, int index, const char *field)
{
    if (lua_type(L, index) != LUA_TSTRING)
        luaL_error(L, "the field %s must be a text", field);
    return arg_string(L, index);
}

static void arg_text(lua_State *L, int index, char *out, size_t size)
{
    size_t length;
    const char *text = luaL_checklstring(L, index, &length);
    if (length >= size || memchr(text, 0, length))
        luaL_error(L, "a text must have at most %d bytes and no zero byte", (int)(size - 1));
    memset(out, 0, size);
    memcpy(out, text, length);
}

static void read_vector(lua_State *L, int index, SvVector *vector)
{
    index = lua_absindex(L, index);
    luaL_checktype(L, index, LUA_TTABLE);
    lua_getfield(L, index, "x");
    vector->x = arg_float(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, index, "y");
    vector->y = arg_float(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, index, "z");
    vector->z = arg_float(L, -1);
    lua_pop(L, 1);
}

static void push_vector(lua_State *L, const SvVector *vector)
{
    lua_createtable(L, 0, 3);
    lua_pushnumber(L, (lua_Number)vector->x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, (lua_Number)vector->y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, (lua_Number)vector->z);
    lua_setfield(L, -2, "z");
}

/* A list of exactly "count" values. */
static void read_array(lua_State *L, int index, lua_Integer count, const char *name)
{
    luaL_checktype(L, index, LUA_TTABLE);
    if ((lua_Integer)lua_rawlen(L, index) != count)
        luaL_error(L, "%s needs %d values", name, (int)count);
}

static uint32_t list_length(lua_State *L, int index)
{
    lua_Unsigned length;
    luaL_checktype(L, index, LUA_TTABLE);
    length = lua_rawlen(L, index);
    if (length > LIST_MAX)
        luaL_error(L, "a list has at most %d values", (int)LIST_MAX);
    return (uint32_t)length;
}

static const char *result_name(SvResult result);

static int fail(lua_State *L, SvResult result)
{
    lua_pushnil(L);
    lua_pushstring(L, result_name(result));
    lua_pushinteger(L, result);
    return 3;
}

static const void *api_table(lua_State *L, unsigned slot, uint32_t id, uint32_t version, const char *name)
{
    LuaPlugin *plugin = self(L);
    /* A table that the host gave for one owner is not for another. A service call changes the owner. */
    if (plugin->api_owner != plugin->host_owner) {
        size_t i;
        for (i = 0; i < SV_LUA_API_MAX; ++i)
            plugin->api[i] = NULL;
        plugin->api_owner = plugin->host_owner;
    }
    if (!plugin->api[slot]) {
        const void *table = NULL;
        SvResult result = plugin->host->get_api(plugin->host_owner, id, version, &table);
        if (result != SV_OK || !table)
            luaL_error(L, "this plugin has no access to sv.%s (%s)", name, result_name(result));
        plugin->api[slot] = table;
    }
    return plugin->api[slot];
}

static void own_only(lua_State *state, const LuaPlugin *plugin);

/* The table of a service that a library or another plugin offers. The function of the generated code holds the table. */
static const void *library_table(lua_State *L, size_t needed)
{
    const uint32_t *table = lua_touserdata(L, lua_upvalueindex(1));
    lua_Integer epoch = lua_tointeger(L, lua_upvalueindex(2));
    if (epoch && (unsigned)epoch != callback_epoch)
        luaL_error(L, "a borrowed service works only in the callback that borrowed it");
    if (!table || table[0] < needed)
        luaL_error(L, "this service is older than the function");
    return table;
}

#include "runtime_lua_api.inc"
#include "runtime_lua_services.inc"
#include "runtime_lua_bridge.inc"
#include "runtime_lua_manual.inc"

static const char *result_name(SvResult result)
{
    if (result >= 0 && (size_t)result < sizeof api_result_names / sizeof api_result_names[0])
        return api_result_names[result];
    return "failed";
}

/* Puts the API namespaces and the constants in the table on the top of the stack. */
static void register_api(lua_State *L)
{
    size_t i;
    for (i = 0; i < sizeof api_namespaces / sizeof api_namespaces[0]; ++i) {
        lua_newtable(L);
        luaL_setfuncs(L, api_namespaces[i].functions, 0);
        lua_setfield(L, -2, api_namespaces[i].name);
    }
    lua_createtable(L, 0, (int)(sizeof api_constants / sizeof api_constants[0]));
    for (i = 0; i < sizeof api_constants / sizeof api_constants[0]; ++i) {
        double value = api_constants[i].value;
        if (value == floor(value) && fabs(value) < 9.0e15)
            lua_pushinteger(L, (lua_Integer)value);
        else
            lua_pushnumber(L, (lua_Number)value);
        lua_setfield(L, -2, api_constants[i].name);
    }
    lua_setfield(L, -2, "const");
}

static int sv_log_function(lua_State *state)
{
    LuaPlugin *plugin = self(state);
    char text[LOG_LINE_MAX];
    clean_text(luaL_checkstring(state, 1), text, sizeof text);
    plugin->host->log(plugin->host_owner, text);
    return 0;
}

static int sv_tell_function(lua_State *state)
{
    lua_Integer actor = luaL_checkinteger(state, 1);
    char text[64];
    clean_text(luaL_checkstring(state, 2), text, sizeof text);
    sv_game_tell((uint64_t)actor, text);
    return 0;
}

static int sv_random_function(lua_State *state)
{
    LuaPlugin *plugin = self(state);
    uint32_t value = 0;
    if (plugin->host->random(plugin->host_owner, &value) != SV_OK)
        return luaL_error(state, "the random state is not ready");
    if (lua_isnoneornil(state, 1)) {
        lua_pushnumber(state, (double)value / 4294967296.0);
    } else {
        lua_Integer top = luaL_checkinteger(state, 1);
        luaL_argcheck(state, top >= 1 && top <= 0x7fffffff, 1, "the limit must be from 1 to 2147483647");
        lua_pushinteger(state, 1 + (lua_Integer)(value % (uint32_t)top));
    }
    return 1;
}

static int sv_status_function(lua_State *state)
{
    LuaPlugin *plugin = self(state);
    SvStatus status;
    memset(&status, 0, sizeof status);
    status.size = sizeof status;
    if (plugin->host->status(plugin->host_owner, &status) != SV_OK)
        return luaL_error(state, "the status is not ready");
    lua_createtable(state, 0, 4);
    lua_pushinteger(state, status.tick);
    lua_setfield(state, -2, "tick");
    lua_pushinteger(state, status.players);
    lua_setfield(state, -2, "players");
    lua_pushinteger(state, status.bots);
    lua_setfield(state, -2, "bots");
    lua_pushinteger(state, status.uptime_ms);
    lua_setfield(state, -2, "uptime_ms");
    return 1;
}

static SvResult run_command(unsigned slot, SvOwner owner, uint64_t actor, const char *arguments)
{
    LuaPlugin *plugin = plugin_of(owner);
    if (!plugin || plugin->dead)
        return SV_FAILED;
    lua_rawgeti(plugin->state, LUA_REGISTRYINDEX, plugin->command_ref[slot]);
    lua_pushinteger(plugin->state, (lua_Integer)actor);
    lua_pushstring(plugin->state, arguments ? arguments : "");
    if (!protected_call(plugin, 2, 1, SV_LUA_CALL_INSTRUCTIONS))
        return plugin->dead ? SV_FAILED : SV_OK;
    /* A text that the command returns goes back to the player. */
    if (lua_type(plugin->state, -1) == LUA_TSTRING) {
        char text[64];
        clean_text(lua_tostring(plugin->state, -1), text, sizeof text);
        sv_game_tell(actor, text);
    }
    lua_pop(plugin->state, 1);
    return SV_OK;
}

#define COMMAND_SLOT(n) \
    static SvResult SV_CALL command_##n(SvOwner owner, uint64_t actor, const char *arguments) \
    { \
        return run_command(n, owner, actor, arguments); \
    }
COMMAND_SLOT(0) COMMAND_SLOT(1) COMMAND_SLOT(2) COMMAND_SLOT(3) COMMAND_SLOT(4) COMMAND_SLOT(5) COMMAND_SLOT(6) COMMAND_SLOT(7)
COMMAND_SLOT(8) COMMAND_SLOT(9) COMMAND_SLOT(10) COMMAND_SLOT(11) COMMAND_SLOT(12) COMMAND_SLOT(13) COMMAND_SLOT(14)
COMMAND_SLOT(15)

static const SvCommandFn command_functions[SV_LUA_COMMAND_MAX] = {
    command_0, command_1, command_2, command_3, command_4, command_5, command_6, command_7,
    command_8, command_9, command_10, command_11, command_12, command_13, command_14, command_15
};

/* A command, an event handler and a timer belong to the plugin itself. A service call has the owner of its caller, so these
 * calls are not allowed there. */
static void own_only(lua_State *state, const LuaPlugin *plugin)
{
    if (plugin->host_owner != plugin->owner)
        luaL_error(state, "this call is not allowed inside a service call");
}

static int sv_command_function(lua_State *state)
{
    LuaPlugin *plugin = self(state);
    const char *name = luaL_checkstring(state, 1);
    const char *permission = luaL_checkstring(state, 2);
    uint32_t level;
    SvResult result;
    luaL_checktype(state, 3, LUA_TFUNCTION);
    if (!strcmp(permission, "public"))
        level = SV_COMMAND_PUBLIC;
    else if (!strcmp(permission, "admin"))
        level = SV_COMMAND_ADMIN;
    else if (!strcmp(permission, "local"))
        level = SV_COMMAND_LOCAL;
    else
        return luaL_argerror(state, 2, "the permission must be public, admin or local");
    if (plugin->command_count >= SV_LUA_COMMAND_MAX)
        return luaL_error(state, "a plugin can have %d commands at most", (int)SV_LUA_COMMAND_MAX);
    own_only(state, plugin);
    result = plugin->host->command(plugin->owner, name, level, command_functions[plugin->command_count]);
    if (result != SV_OK)
        return luaL_error(state, "the host refused the command (code %d)", (int)result);
    lua_pushvalue(state, 3);
    plugin->command_ref[plugin->command_count++] = luaL_ref(state, LUA_REGISTRYINDEX);
    return 0;
}

static SvResult SV_CALL event_function(SvOwner owner, const SvEvent *event);

static SvResult subscribe(LuaPlugin *plugin)
{
    return plugin->host->subscribe(plugin->owner, plugin->mask, event_function);
}

static int sv_on_function(lua_State *state)
{
    LuaPlugin *plugin = self(state);
    const char *name = luaL_checkstring(state, 1);
    size_t i;
    luaL_checktype(state, 2, LUA_TFUNCTION);
    own_only(state, plugin);
    for (i = 0; i < EVENT_COUNT; ++i)
        if (!strcmp(events[i].name, name))
            break;
    if (i == EVENT_COUNT)
        return luaL_argerror(state, 1, "this event does not exist");
    if (plugin->handler_ref[i] != LUA_NOREF)
        luaL_unref(state, LUA_REGISTRYINDEX, plugin->handler_ref[i]);
    plugin->mask |= events[i].bit;
    {
        SvResult result = subscribe(plugin);
        if (result != SV_OK) {
            plugin->mask &= ~events[i].bit;
            plugin->handler_ref[i] = LUA_NOREF;
            return luaL_error(state, "the host refused the event %s (code %d)", name, (int)result);
        }
    }
    lua_pushvalue(state, 2);
    plugin->handler_ref[i] = luaL_ref(state, LUA_REGISTRYINDEX);
    return 0;
}

static int timer_function(lua_State *state, int repeat)
{
    LuaPlugin *plugin = self(state);
    lua_Integer ticks = luaL_checkinteger(state, 1);
    unsigned id;
    SvResult result;
    luaL_checktype(state, 2, LUA_TFUNCTION);
    own_only(state, plugin);
    luaL_argcheck(state, ticks >= 1 && ticks <= 0x7fffffff, 1, "the delay must be from 1 to 2147483647 ticks");
    for (id = 0; id < SV_TIMER_MAX; ++id)
        if (plugin->timer_ref[id] == LUA_NOREF)
            break;
    if (id == SV_TIMER_MAX)
        return luaL_error(state, "a plugin can have %d timers at most", (int)SV_TIMER_MAX);
    if (!(plugin->mask & SV_EVENT_EXT_BIT(1))) {
        plugin->mask |= SV_EVENT_EXT_BIT(1);
        result = subscribe(plugin);
        if (result != SV_OK) {
            plugin->mask &= ~SV_EVENT_EXT_BIT(1);
            return luaL_error(state, "the host refused the timers (code %d)", (int)result);
        }
    }
    result = repeat ? plugin->host->every(plugin->owner, (uint32_t)ticks, id)
                    : plugin->host->after(plugin->owner, (uint32_t)ticks, id);
    if (result != SV_OK)
        return luaL_error(state, "the host refused the timer (code %d)", (int)result);
    lua_pushvalue(state, 2);
    plugin->timer_ref[id] = luaL_ref(state, LUA_REGISTRYINDEX);
    plugin->timer_every[id] = (unsigned char)repeat;
    return 0;
}

static int sv_after_function(lua_State *state)
{
    return timer_function(state, 0);
}

static int sv_every_function(lua_State *state)
{
    return timer_function(state, 1);
}

static const luaL_Reg sv_functions[] = {
    { "log", sv_log_function },
    { "tell", sv_tell_function },
    { "random", sv_random_function },
    { "status", sv_status_function },
    { "command", sv_command_function },
    { "on", sv_on_function },
    { "after", sv_after_function },
    { "every", sv_every_function },
    { NULL, NULL },
};

/* ------------------------------------------------------------ events */

static void set_integer(lua_State *state, const char *key, lua_Integer value)
{
    lua_pushinteger(state, value);
    lua_setfield(state, -2, key);
}

static void set_text(lua_State *state, const char *key, const char *text, size_t size)
{
    lua_pushlstring(state, text, strnlen(text, size));
    lua_setfield(state, -2, key);
}

static void set_boolean(lua_State *state, const char *key, int value)
{
    lua_pushboolean(state, value);
    lua_setfield(state, -2, key);
}

/* The table that a handler gets. A game record gives its references and its two numbers. The other records give their own fields.
 * A record that is too short for its kind gives only kind and tick. */
static void push_event(lua_State *state, const EventDef *def, const SvEvent *event)
{
    lua_createtable(state, 0, 10);
    lua_pushstring(state, def->name);
    lua_setfield(state, -2, "kind");
    set_integer(state, "tick", event->tick);
    switch (def->kind) {
    case SV_EVENT_CHAT:
        if (event->size >= sizeof(SvChatEvent)) {
            const SvChatEvent *chat = (const SvChatEvent *)event;
            set_integer(state, "player", (lua_Integer)chat->player);
            set_text(state, "text", chat->text, sizeof chat->text);
        }
        return;
    case SV_EVENT_PHONE_DIGIT:
    case SV_EVENT_PHONE_CALL:
        if (event->size >= sizeof(SvPhoneEvent)) {
            const SvPhoneEvent *phone = (const SvPhoneEvent *)event;
            set_integer(state, "phone", (lua_Integer)phone->phone);
            set_integer(state, "number", phone->number);
            set_integer(state, "human", (lua_Integer)phone->human);
        }
        return;
    case SV_EVENT_DAMAGE:
        if (event->size >= sizeof(SvDamageEvent)) {
            const SvDamageEvent *damage = (const SvDamageEvent *)event;
            set_integer(state, "attacker", (lua_Integer)damage->attacker);
            set_integer(state, "human", (lua_Integer)damage->human);
            set_integer(state, "object", (lua_Integer)damage->object);
            set_integer(state, "source", damage->source);
            set_integer(state, "amount", damage->amount);
        }
        return;
    case SV_EVENT_CONFIG:
        if (event->size >= sizeof(SvConfigEvent)) {
            const SvConfigEvent *config = (const SvConfigEvent *)event;
            set_text(state, "key", config->key, sizeof config->key);
            set_text(state, "old_value", config->old_value, sizeof config->old_value);
            set_text(state, "new_value", config->new_value, sizeof config->new_value);
        }
        return;
    case SV_EVENT_SETTING:
        if (event->size >= sizeof(SvSettingEvent)) {
            const SvSettingEvent *setting = (const SvSettingEvent *)event;
            set_text(state, "name", setting->name, sizeof setting->name);
            set_integer(state, "plugin", setting->owner);
            set_integer(state, "type", setting->type);
            set_integer(state, "before", setting->before);
            set_integer(state, "after", setting->after);
        }
        return;
    case SV_EVENT_ACCOUNT_SAVE:
        if (event->size >= sizeof(SvAccountSaveEvent)) {
            const SvAccountSaveEvent *save = (const SvAccountSaveEvent *)event;
            set_integer(state, "account", (lua_Integer)save->account);
            set_integer(state, "reason", save->reason);
        }
        return;
    case SV_EVENT_CORE_COMMAND:
        if (event->size >= sizeof(SvCoreCommandEvent)) {
            const SvCoreCommandEvent *command = (const SvCoreCommandEvent *)event;
            set_integer(state, "player", (lua_Integer)command->player);
            set_text(state, "name", command->name, sizeof command->name);
            set_text(state, "arguments", command->arguments, sizeof command->arguments);
            set_text(state, "builtin", command->builtin, sizeof command->builtin);
        }
        return;
    case SV_EVENT_ADMIN_LOGIN:
    case SV_EVENT_ADMIN_SUCCESS:
        if (event->size >= sizeof(SvAdminLoginEvent)) {
            const SvAdminLoginEvent *login = (const SvAdminLoginEvent *)event;
            set_integer(state, "player", (lua_Integer)login->player);
        }
        return;
    default:
        break;
    }
    if (event->size >= sizeof(SvGameEvent)) {
        const SvGameEvent *game = (const SvGameEvent *)event;
        set_integer(state, "player", (lua_Integer)game->player);
        set_integer(state, "human", (lua_Integer)game->human);
        set_integer(state, "actor", (lua_Integer)game->actor);
        set_integer(state, "account", (lua_Integer)game->account);
        set_integer(state, "item", (lua_Integer)game->item);
        set_integer(state, "object", (lua_Integer)game->object);
        set_integer(state, "value", game->value);
        set_integer(state, "extra", game->extra);
        if (def->kind == SV_EVENT_LOST)
            set_integer(state, "lost", game->lost);
    }
}

static SvResult timer_event(LuaPlugin *plugin, const SvTimerEvent *timer)
{
    unsigned id = timer->id;
    if (id >= SV_TIMER_MAX || plugin->timer_ref[id] == LUA_NOREF)
        return SV_OK;
    lua_rawgeti(plugin->state, LUA_REGISTRYINDEX, plugin->timer_ref[id]);
    lua_pushinteger(plugin->state, id);
    if (!protected_call(plugin, 1, 1, SV_LUA_CALL_INSTRUCTIONS))
        return plugin->dead ? SV_FAILED : SV_OK;
    /* A timer that came by "after" runs once. One that came by "every" stops for a false result. */
    if (!plugin->timer_every[id] || (lua_isboolean(plugin->state, -1) && !lua_toboolean(plugin->state, -1))) {
        luaL_unref(plugin->state, LUA_REGISTRYINDEX, plugin->timer_ref[id]);
        plugin->timer_ref[id] = LUA_NOREF;
    }
    lua_pop(plugin->state, 1);
    return SV_OK;
}

/* The answer of a handler, on the top of the stack. The events with a decision read it. false denies. The host passes a record as
 * const, and the field that each record names as writable is the only one that is written here. */
static SvResult decide(lua_State *state, const EventDef *def, const SvEvent *event)
{
    int top_is_false = lua_isboolean(state, -1) && !lua_toboolean(state, -1);
    switch (def->kind) {
    case SV_EVENT_JOIN:
    case SV_EVENT_PHONE_DIGIT:
    case SV_EVENT_PHONE_CALL:
    case SV_EVENT_ADMIN_LOGIN:
        return top_is_false ? SV_DENIED : SV_OK;
    case SV_EVENT_CHAT:
        if (top_is_false)
            return SV_DENIED;
        /* A text for the chat replaces the text of the player. */
        if (lua_type(state, -1) == LUA_TSTRING && event->size >= sizeof(SvChatEvent)) {
            size_t length;
            const char *text = lua_tolstring(state, -1, &length);
            SvChatEvent *chat = (SvChatEvent *)event;
            if (length >= 1 && length < sizeof chat->replacement) {
                memcpy(chat->replacement, text, length);
                chat->replacement[length] = 0;
            }
        }
        return SV_OK;
    case SV_EVENT_DAMAGE:
        if (top_is_false)
            return SV_DENIED;
        /* A number is the new amount. The host ignores an amount that is out of range. */
        if (lua_type(state, -1) == LUA_TNUMBER && event->size >= sizeof(SvDamageEvent)) {
            lua_Integer amount = lua_tointeger(state, -1);
            if (amount >= 0 && amount <= SV_DAMAGE_MAX)
                ((SvDamageEvent *)event)->new_amount = (int32_t)amount;
        }
        return SV_OK;
    case SV_EVENT_CORE_COMMAND:
        /* true allows the command, false denies it, and nothing keeps the default of the game. */
        if (event->size >= sizeof(SvCoreCommandEvent) && lua_type(state, -1) == LUA_TBOOLEAN)
            ((SvCoreCommandEvent *)event)->decision = lua_toboolean(state, -1) ? SV_COMMAND_ALLOW : SV_COMMAND_DENY;
        return SV_OK;
    default:
        return SV_OK;
    }
}

static SvResult SV_CALL event_function(SvOwner owner, const SvEvent *event)
{
    LuaPlugin *plugin = plugin_of(owner);
    size_t i;
    SvResult answer = SV_OK;
    if (!plugin || plugin->dead)
        return plugin ? SV_FAILED : SV_OK;
    if (event->kind == SV_EVENT_TIMER && event->size >= sizeof(SvTimerEvent))
        return timer_event(plugin, (const SvTimerEvent *)event);
    for (i = 0; i < EVENT_COUNT; ++i)
        if (events[i].kind == event->kind)
            break;
    if (i == EVENT_COUNT || plugin->handler_ref[i] == LUA_NOREF)
        return SV_OK;
    lua_rawgeti(plugin->state, LUA_REGISTRYINDEX, plugin->handler_ref[i]);
    push_event(plugin->state, &events[i], event);
    if (!protected_call(plugin, 1, 1, events[i].budget))
        return plugin->dead ? SV_FAILED : SV_OK;
    answer = decide(plugin->state, &events[i], event);
    lua_pop(plugin->state, 1);
    return answer;
}

/* ------------------------------------------------------------ the sandbox */

/* load for text only. A binary chunk could hold bytecode that Lua does not check. */
static int safe_load(lua_State *state)
{
    size_t length;
    const char *text = luaL_checklstring(state, 1, &length);
    const char *name = luaL_optstring(state, 2, "=(load)");
    if (luaL_loadbufferx(state, text, length, name, "t") == LUA_OK)
        return 1;
    lua_pushnil(state);
    lua_insert(state, -2);
    return 2;
}

static int safe_collectgarbage(lua_State *state)
{
    lua_pushinteger(state, lua_gc(state, LUA_GCCOUNT));
    return 1;
}

/* The functions that catch an error (pcall, xpcall, coroutine.resume) would let a script go on after the work limit: the loop
 * "while true do pcall(f) end" would never stop. These wrappers raise the error again when the call has no work left. */
static int guarded_finish(lua_State *state, int status, lua_KContext context)
{
    (void)status;
    (void)context;
    if (sv_lua_budget <= 0)
        return luaL_error(state, "work limit");
    return lua_gettop(state);
}

static int guarded(lua_State *state)
{
    int count = lua_gettop(state);
    lua_pushvalue(state, lua_upvalueindex(1));
    lua_insert(state, 1);
    lua_callk(state, count, LUA_MULTRET, 0, guarded_finish);
    return guarded_finish(state, LUA_OK, 0);
}

/* Replaces field "name" of the table on the top of the stack by a guarded version of it. */
static void guard_field(lua_State *state, const char *name)
{
    lua_getfield(state, -1, name);
    lua_pushcclosure(state, guarded, 1);
    lua_setfield(state, -2, name);
}

static void open_library(lua_State *state, const char *name, lua_CFunction opener)
{
    luaL_requiref(state, name, opener, 1);
    lua_pop(state, 1);
}

static void remove_field(lua_State *state, int table, const char *name)
{
    lua_pushnil(state);
    lua_setfield(state, table, name);
}

/* Only the libraries with no access to the system. The random functions of math wait for the stream of the host. */
static void open_safe(lua_State *state)
{
    static const char *const base_removed[] = { "dofile", "loadfile", "print", "require" };
    size_t i;
    open_library(state, "_G", luaopen_base);
    open_library(state, LUA_COLIBNAME, luaopen_coroutine);
    open_library(state, LUA_TABLIBNAME, luaopen_table);
    open_library(state, LUA_STRLIBNAME, luaopen_string);
    open_library(state, LUA_MATHLIBNAME, luaopen_math);
    open_library(state, LUA_UTF8LIBNAME, luaopen_utf8);
    lua_pushglobaltable(state);
    for (i = 0; i < sizeof base_removed / sizeof base_removed[0]; ++i)
        remove_field(state, -2, base_removed[i]);
    lua_pushcfunction(state, safe_load);
    lua_setfield(state, -2, "load");
    lua_pushcfunction(state, safe_collectgarbage);
    lua_setfield(state, -2, "collectgarbage");
    guard_field(state, "pcall");
    guard_field(state, "xpcall");
    lua_pop(state, 1);
    lua_getglobal(state, LUA_COLIBNAME);
    guard_field(state, "resume");
    lua_pop(state, 1);
    lua_getglobal(state, LUA_STRLIBNAME);
    remove_field(state, -2, "dump");
    lua_pop(state, 1);
    lua_getglobal(state, LUA_MATHLIBNAME);
    remove_field(state, -2, "random");
    remove_field(state, -2, "randomseed");
    lua_pop(state, 1);
}

/* ------------------------------------------------------------ enable and disable */

static void refuse(LuaPlugin *plugin, const char *message)
{
    const SvPlugins *api = NULL;
    char reason[REASON_MAX + 1];
    size_t i;
    if (plugin->host->get_api(plugin->owner, SV_API_PLUGINS, SV_PLUGINS_VERSION, (const void **)&api) != SV_OK || !api)
        return;
    for (i = 0; i < REASON_MAX && message[i]; ++i)
        reason[i] = message[i] >= 0x20 && message[i] <= 0x7e ? message[i] : '?';
    reason[i] = 0;
    if (i)
        api->refuse(plugin->owner, reason);
}

static void free_plugin(LuaPlugin *plugin)
{
    services_release(plugin->owner);
    if (plugin->state)
        lua_close(plugin->state);
    memset(plugin, 0, sizeof *plugin);
}

static SvResult SV_CALL enable_function(const SvHost *host, SvOwner owner)
{
    Script *script = sv_plugins_runtime_data(owner);
    LuaPlugin *plugin;
    lua_State *state;
    size_t i;
    if (owner < 1 || owner > SV_PLUGIN_MAX || !script)
        return SV_STATE;
    plugin = &plugins[owner - 1];
    free_plugin(plugin);
    plugin->host = host;
    plugin->owner = owner;
    plugin->host_owner = owner;
    plugin->api_owner = owner;
    state = lua_newstate(allocate, plugin);
    if (!state)
        return SV_LIMIT;
    plugin->state = state;
    *(LuaPlugin **)lua_getextraspace(state) = plugin;
    for (i = 0; i < EVENT_COUNT; ++i)
        plugin->handler_ref[i] = LUA_NOREF;
    for (i = 0; i < SV_TIMER_MAX; ++i)
        plugin->timer_ref[i] = LUA_NOREF;
    lua_sethook(state, count_hook, LUA_MASKCOUNT, HOOK_STEP);
    open_safe(state);
    luaL_newlib(state, sv_functions);
    register_api(state);
    lua_setglobal(state, "sv");
    if (luaL_loadbufferx(state, script->text, script->length, "@main.lua", "t") != LUA_OK) {
        char text[LOG_LINE_MAX];
        clean_text(lua_tostring(state, -1), text, sizeof text);
        sv_error("[%s] %s", sv_plugins_module_id(owner), text);
        refuse(plugin, text);
        free_plugin(plugin);
        return SV_FAILED;
    }
    if (!protected_call(plugin, 0, 0, SV_LUA_LOAD_INSTRUCTIONS)) {
        refuse(plugin, "The script stopped with an error. See the log");
        free_plugin(plugin);
        return SV_FAILED;
    }
    return SV_OK;
}

static void SV_CALL disable_function(SvOwner owner)
{
    if (owner >= 1 && owner <= SV_PLUGIN_MAX)
        free_plugin(&plugins[owner - 1]);
}

/* ------------------------------------------------------------ load */

static int read_script(const char *path, Script *script, char *problem, size_t size)
{
    FILE *file = fopen(path, "rb");
    long length;
    if (!file) {
        snprintf(problem, size, "Cannot open the script.");
        return 0;
    }
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        snprintf(problem, size, "Cannot read the size of the script.");
        return 0;
    }
    if (length == 0 || (unsigned long)length > SV_LUA_SCRIPT_LIMIT) {
        fclose(file);
        snprintf(problem, size, "The script must have 1 byte to 1 MiB.");
        return 0;
    }
    script->text = malloc((size_t)length);
    if (!script->text || fread(script->text, 1, (size_t)length, file) != (size_t)length) {
        free(script->text);
        script->text = NULL;
        fclose(file);
        snprintf(problem, size, "Cannot read the script.");
        return 0;
    }
    fclose(file);
    script->length = (size_t)length;
    return 1;
}

int sv_lua_available(void)
{
    return 1;
}

SvResult sv_lua_load(SvModule *module)
{
    Script *script;
    if (module->runtime_data)
        return SV_OK;
    script = calloc(1, sizeof *script);
    if (!script)
        return SV_LIMIT;
    if (!read_script(module->path, script, module->reason, sizeof module->reason)) {
        free(script);
        return SV_IO;
    }
    module->runtime_data = script;
    memset(&module->plugin, 0, sizeof module->plugin);
    module->plugin.size = sizeof module->plugin;
    module->plugin.abi = SV_PLUGIN_ABI;
    snprintf(module->plugin.id, sizeof module->plugin.id, "%s", module->id);
    snprintf(module->plugin.version, sizeof module->plugin.version, "%s", module->version);
    module->plugin.flags = module->live ? SV_PLUGIN_LIVE : 0u;
    module->plugin.enable = enable_function;
    module->plugin.disable = disable_function;
    module->validated = 1;
    return SV_OK;
}

void sv_lua_unload(SvModule *module)
{
    Script *script = module->runtime_data;
    if (!script)
        return;
    free(script->text);
    free(script);
    module->runtime_data = NULL;
}

/* Parses the script in a throwaway state. Nothing of it runs. */
int sv_lua_check(const char *path, char *problem, size_t size)
{
    Script script = { NULL, 0 };
    lua_State *state;
    int ok;
    if (!read_script(path, &script, problem, size))
        return 0;
    state = luaL_newstate();
    if (!state) {
        free(script.text);
        snprintf(problem, size, "Out of memory.");
        return 0;
    }
    ok = luaL_loadbufferx(state, script.text, script.length, "@main.lua", "t") == LUA_OK;
    if (!ok)
        clean_text(lua_tostring(state, -1), problem, size);
    lua_close(state);
    free(script.text);
    return ok;
}

#endif /* SV_HAVE_LUA */
