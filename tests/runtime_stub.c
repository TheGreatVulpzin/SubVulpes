/* The script runtimes for a test target that only reads manifests. No script runtime is inside. */
#include "runtime.h"

#include <stdio.h>
#include <string.h>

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
