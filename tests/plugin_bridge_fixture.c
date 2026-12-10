/* A native library with a Lua bridge written by hand. The functions of the bridge use every part of the interface of the values.
 * A Lua test plugin calls them and the test reads the results. */
#include <stdio.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_plugins_api.h"
#include "sv_lua_bridge.h"

static const SvHost *host_table;

static const char *const names[] = { "add", "echo", "many", "code", "text", "pool", "owner", "nothing" };

static SvResult SV_CALL call(SvOwner caller, uint32_t index, const SvLuaValues *v)
{
    switch (index) {
    case 0: {
        int64_t a, b;
        if (v->argc != 2 || v->to_integer(v, 0, &a) != SV_OK || v->to_integer(v, 1, &b) != SV_OK)
            return v->fail(v, "add needs two integers");
        return v->return_integer(v, a + b);
    }
    case 1: {
        /* Reads a record and writes it back as a new table. */
        uint32_t count_slot, name_slot, list_slot, inner_slot, x_slot, table, list, inner, i, n;
        const char *name;
        uint32_t length;
        int64_t count;
        double x;
        if (v->argc != 1 || v->kind(v, 0) != SV_LUA_TABLE)
            return v->fail(v, "echo needs a table");
        if (v->field(v, 0, "name", &name_slot) != SV_OK || v->to_text(v, name_slot, &name, &length) != SV_OK)
            return v->fail(v, "the field name must be a text");
        if (v->field(v, 0, "count", &count_slot) != SV_OK || v->to_integer(v, count_slot, &count) != SV_OK)
            return v->fail(v, "the field count must be an integer");
        if (v->new_table(v, &table) != SV_OK)
            return SV_LIMIT;
        v->set_text(v, table, "name", name);
        v->set_integer(v, table, "count", count);
        if (v->field(v, 0, "list", &list_slot) == SV_OK && v->length(v, list_slot, &n) == SV_OK) {
            if (v->set_table(v, table, "list", &list) != SV_OK)
                return SV_LIMIT;
            for (i = 1; i <= n; ++i) {
                uint32_t element;
                int64_t item;
                if (v->element(v, list_slot, i, &element) != SV_OK || v->to_integer(v, element, &item) != SV_OK)
                    return v->fail(v, "the list must have integers");
                v->append_integer(v, list, item);
            }
        }
        if (v->field(v, 0, "inner", &inner_slot) == SV_OK) {
            if (v->field(v, inner_slot, "x", &x_slot) != SV_OK || v->to_number(v, x_slot, &x) != SV_OK)
                return v->fail(v, "the field x must be a number");
            v->set_table(v, table, "inner", &inner);
            v->set_number(v, inner, "x", x);
            v->set_boolean(v, inner, "seen", 1);
        }
        return v->return_table(v, table);
    }
    case 2:
        v->return_integer(v, 1);
        v->return_text(v, "two");
        return v->return_boolean(v, 1);
    case 3:
        return SV_CONFLICT;
    case 4: {
        const char *text;
        uint32_t length, slot;
        if (v->argc != 1 || v->to_text(v, 0, &text, &length) != SV_OK)
            return v->fail(v, "text needs a text");
        (void)slot;
        return v->return_text(v, text);
    }
    case 5: {
        /* The pool has a limit. A list of 5000 integers does not fit. */
        uint32_t table, i;
        SvResult result = v->new_table(v, &table);
        for (i = 0; result == SV_OK && i < 5000; ++i)
            result = v->append_integer(v, table, (int64_t)i);
        return result;
    }
    case 6: {
        char line[64];
        snprintf(line, sizeof line, "bridge owner %u", caller);
        host_table->log(caller, line);
        return v->return_integer(v, (int64_t)caller);
    }
    default:
        return v->return_nil(v);
    }
}

static const SvLuaBridge bridge = { sizeof bridge, SV_LUA_BRIDGE_VERSION, sizeof names / sizeof names[0], names, call };
static const struct { uint32_t size, version; } table = { sizeof table, 1u };

static SvResult SV_CALL enable(const SvHost *host, SvOwner owner)
{
    const SvPlugins *plugins;
    SvResult result;
    host_table = host;
    if (host->get_api(owner, SV_API_PLUGINS, SV_PLUGINS_VERSION, (const void **)&plugins) != SV_OK)
        return SV_FAILED;
    result = plugins->provide(owner, "test.bridge", 1u, &table);
    if (result != SV_OK)
        return result;
    return plugins->provide(owner, "test.bridge.lua", SV_LUA_BRIDGE_VERSION, &bridge);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (!plugin || abi != SV_PLUGIN_ABI || plugin->size != sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "test.bridge");
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
