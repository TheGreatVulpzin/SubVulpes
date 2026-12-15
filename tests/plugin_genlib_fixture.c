/* A native library whose Lua bridge comes from tools/sdk/gen_bridge.py. The table has the shapes of tests/genbridge/sv_genlib.h. */
#include <stdio.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_plugins_api.h"
#include "sv_genlib.h"
#include "sv_genlib_lua.h"

static const SvHost *host_table;
static SvGenItem stored[SV_GENLIB_SLOTS];
static int used[SV_GENLIB_SLOTS];
static char note_copy[SV_GENLIB_SLOTS][64];

static SvResult SV_CALL add(SvOwner caller, int32_t a, int32_t b, int32_t *sum)
{
    (void)caller;
    *sum = a + b;
    return SV_OK;
}

static SvResult SV_CALL move(SvOwner caller, float factor, SvVector from, SvVector *to)
{
    (void)caller;
    to->x = from.x * factor;
    to->y = from.y * factor;
    to->z = from.z * factor;
    return SV_OK;
}

static SvResult SV_CALL greet(SvOwner caller, const char *name, uint32_t *length)
{
    char line[96];
    *length = (uint32_t)strlen(name);
    snprintf(line, sizeof line, "hello %s from owner %u", name, (unsigned)caller);
    host_table->log(caller, line);
    return SV_OK;
}

static SvResult SV_CALL store(SvOwner caller, uint32_t slot, const SvGenItem *item)
{
    (void)caller;
    if (slot >= SV_GENLIB_SLOTS || item->size != sizeof *item)
        return SV_INVALID;
    stored[slot] = *item;
    if (item->note) {
        strncpy(note_copy[slot], item->note, sizeof note_copy[slot] - 1);
        stored[slot].note = note_copy[slot];
    }
    used[slot] = 1;
    return SV_OK;
}

static SvResult SV_CALL load(SvOwner caller, uint32_t slot, SvGenItem *item)
{
    (void)caller;
    if (slot >= SV_GENLIB_SLOTS || item->size != sizeof *item)
        return SV_INVALID;
    if (!used[slot])
        return SV_NOT_FOUND;
    *item = stored[slot];
    return SV_OK;
}

static SvResult SV_CALL sum_list(SvOwner caller, const int32_t *values, uint32_t count, int64_t *total)
{
    uint32_t i;
    (void)caller;
    *total = 0;
    for (i = 0; i < count; ++i)
        *total += values[i];
    return SV_OK;
}

static SvResult SV_CALL sum_parts(SvOwner caller, const SvGenPart *parts, uint32_t count, double *total)
{
    uint32_t i;
    (void)caller;
    *total = 0;
    for (i = 0; i < count; ++i)
        *total += parts[i].a + parts[i].b;
    return SV_OK;
}

static SvResult SV_CALL triple(SvOwner caller, const int32_t values[3], int32_t *sum)
{
    (void)caller;
    *sum = values[0] + values[1] + values[2];
    return SV_OK;
}

static SvResult SV_CALL two(SvOwner caller, int32_t *first, double *second)
{
    (void)caller;
    *first = 7;
    *second = 0.5;
    return SV_OK;
}

static SvResult SV_CALL code(SvOwner caller)
{
    (void)caller;
    return SV_CONFLICT;
}

static SvResult SV_CALL nothing(SvOwner caller)
{
    (void)caller;
    return SV_OK;
}

static const SvGenLib table = { sizeof table, SV_GENLIB_VERSION, add, move, greet, store, load, sum_list, sum_parts, triple, two,
                                code, nothing };

static SvResult SV_CALL enable(const SvHost *host, SvOwner owner)
{
    const SvPlugins *plugins;
    SvResult result;
    host_table = host;
    if (host->get_api(owner, SV_API_PLUGINS, SV_PLUGINS_VERSION, (const void **)&plugins) != SV_OK)
        return SV_FAILED;
    result = plugins->provide(owner, SV_GENLIB_API, SV_GENLIB_VERSION, &table);
    if (result != SV_OK)
        return result;
    /* The generated file offers the API test.genlib.lua. */
    return sv_genlib_lua_provide(plugins, owner, &table);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (!plugin || abi != SV_PLUGIN_ABI || plugin->size != sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "test.genlib");
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
