#ifndef SV_RUNTIME_H
#define SV_RUNTIME_H

#include "plugin_internal.h"

/* Script runtimes. A script plugin is a module like any other: the adapter fills the SvPlugin descriptor of the module, so the
 * host enables it, gives it its events and commands, and removes its resources as it does for a native plugin. The adapter
 * gives the script no more than the host gives a native plugin with the same capabilities. */

/* The numbers below are the limits of one Lua plugin. A script that goes past a limit fails that call, and the error is logged. */
#define SV_LUA_MEMORY_LIMIT (8u * 1024u * 1024u)
#define SV_LUA_SCRIPT_LIMIT (1024u * 1024u)
#define SV_LUA_CALL_INSTRUCTIONS 200000u
#define SV_LUA_LOAD_INSTRUCTIONS 5000000u
#define SV_LUA_COMMAND_MAX 16u
#define SV_LUA_ERROR_LIMIT 10u

/* 1 when this server has the Lua runtime inside. */
int sv_lua_available(void);
/* Reads the script of the module (the file of its manifest) and fills module->plugin. The script runs at enable. */
SvResult sv_lua_load(SvModule *module);
/* Frees what sv_lua_load made. Safe to call twice. */
void sv_lua_unload(SvModule *module);
/* Checks that the script is a plain file of the right size that Lua can parse. It writes a problem text for the owner. */
int sv_lua_check(const char *path, char *problem, size_t size);

/* In plugin_host.c: what the adapter needs to find its module from the owner that the host gives. */
void *sv_plugins_runtime_data(SvOwner owner);
const char *sv_plugins_module_id(SvOwner owner);

#endif
