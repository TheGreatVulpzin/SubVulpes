/* A native library with the table of Ayalog. A Lua test plugin calls it through the generated binding, and the record goes to the
 * log, so the test can read what the binding passed. */
#include <stdio.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_plugins_api.h"
#include "lua_libraries/sv_ayalog.h"

static const SvHost *host_table;

static SvResult SV_CALL record(SvOwner caller, const SvLogEntry *entry)
{
    char line[256];
    const char *c;
    if (entry->size < sizeof *entry || !entry->action || !entry->action[0])
        return SV_INVALID;
    /* The action has lowercase letters, digits, underscores and hyphens, as the real service asks. */
    for (c = entry->action; *c; ++c)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-'))
            return SV_INVALID;
    snprintf(line, sizeof line, "RECORD kind=%u action=%s actor=%llu target=%llu result=%d detail=%s", entry->kind,
             entry->action, (unsigned long long)entry->actor, (unsigned long long)entry->target, (int)entry->result,
             entry->detail ? entry->detail : "(none)");
    host_table->log(caller, line);
    return SV_OK;
}

static SvLogging table = { sizeof table, SV_LOGGING_VERSION, record };

static SvResult SV_CALL enable(const SvHost *host, SvOwner owner)
{
    const SvPlugins *plugins;
    host_table = host;
    if (host->get_api(owner, SV_API_PLUGINS, SV_PLUGINS_VERSION, (const void **)&plugins) != SV_OK)
        return SV_FAILED;
    return plugins->provide(owner, SV_LOGGING_API, SV_LOGGING_VERSION, &table);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (!plugin || abi != SV_PLUGIN_ABI || plugin->size != sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "sv.ayalog");
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
