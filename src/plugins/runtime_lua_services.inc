/* Services between plugins. A Lua plugin offers a table of functions with plugins.provide, and another plugin finds it with
 * plugins.find or plugins.borrow. The same two functions give a Lua plugin the service of a native library, such as Patchouli
 * or Ayalog, when the generated code has a binding for it (lua_libraries).
 *
 * The host keeps the rules: the name, the version, the dependency, the order of start and stop. This code only adds the call
 * from one Lua state to another one. A value that goes between two plugins is copied, so the plugins never share a table. */

#define SERVICE_NAME_MAX 64
#define SERVICE_FUNCTIONS_MAX 64
#define SERVICE_ARGS_MAX 16
#define SERVICE_RESULTS_MAX 8
#define SERVICE_DEPTH_MAX 4
#define SERVICE_NODES_MAX 1024
#define SERVICE_TEXT_MAX 65536

/* The host reads the first two fields of a table that a plugin offers. */
typedef struct {
    uint32_t size, version;
    SvOwner owner;
    int ref;    /* The table of functions, in the registry of the state of the provider. */
    int used;
} LuaService;

static LuaService services[SV_PLUGINS_API_MAX];

/* The slot of a table that the host gave back, or NULL when the table is not one of ours. */
static LuaService *service_of(const void *table)
{
    uintptr_t offset = (uintptr_t)table - (uintptr_t)services;
    LuaService *service;
    if ((uintptr_t)table < (uintptr_t)services || offset >= sizeof services || offset % sizeof(LuaService))
        return NULL;
    service = &services[offset / sizeof(LuaService)];
    return service->used ? service : NULL;
}

/* A plugin that stops takes its services away. The host removes the names at the same time. */
static void services_release(SvOwner owner)
{
    size_t i;
    for (i = 0; i < SV_PLUGINS_API_MAX; ++i)
        if (services[i].used && services[i].owner == owner)
            memset(&services[i], 0, sizeof services[i]);
}

/* ---- copy of a value from one state to the other. The code reads "from" without a change that can fail, and it raises the
 * errors in "to". The caller runs it inside a protected call of "to". */

typedef struct {
    lua_State *from, *to;
    int nodes;
} Copy;

static void copy_value(Copy *copy, int index, int depth)
{
    lua_State *from = copy->from, *to = copy->to;
    index = lua_absindex(from, index);
    switch (lua_type(from, index)) {
    case LUA_TNIL:
        lua_pushnil(to);
        break;
    case LUA_TBOOLEAN:
        lua_pushboolean(to, lua_toboolean(from, index));
        break;
    case LUA_TNUMBER:
        if (lua_isinteger(from, index))
            lua_pushinteger(to, lua_tointeger(from, index));
        else
            lua_pushnumber(to, lua_tonumber(from, index));
        break;
    case LUA_TSTRING: {
        size_t length;
        const char *text = lua_tolstring(from, index, &length);
        if (length > SERVICE_TEXT_MAX)
            luaL_error(to, "a text for a service has at most %d bytes", SERVICE_TEXT_MAX);
        lua_pushlstring(to, text, length);
        break;
    }
    case LUA_TTABLE:
        if (depth >= SERVICE_DEPTH_MAX)
            luaL_error(to, "a table for a service has at most %d levels", SERVICE_DEPTH_MAX);
        if (!lua_checkstack(from, 4))
            luaL_error(to, "a table for a service is too deep");
        lua_newtable(to);
        lua_pushnil(from);
        while (lua_next(from, index)) {
            int key_type = lua_type(from, -2);
            if (++copy->nodes > SERVICE_NODES_MAX)
                luaL_error(to, "a table for a service has at most %d values", SERVICE_NODES_MAX);
            if (key_type != LUA_TSTRING && key_type != LUA_TNUMBER)
                luaL_error(to, "a table for a service has only text and number keys");
            copy_value(copy, -2, depth + 1);
            copy_value(copy, -1, depth + 1);
            lua_rawset(to, -3);
            lua_pop(from, 1);
        }
        break;
    default:
        luaL_error(to, "a %s cannot go to another plugin", lua_typename(from, lua_type(from, index)));
    }
}

typedef struct {
    lua_State *caller;
    const LuaService *service;
    const char *name;
    int count;
} ServiceCall;

typedef struct {
    lua_State *provider;
    int first, count;
} ServiceResults;

/* Runs in the state of the provider, inside lua_pcall: takes the function, copies the arguments and calls it. */
static int service_enter(lua_State *P)
{
    const ServiceCall *call = lua_touserdata(P, 1);
    Copy copy;
    int i;
    copy.from = call->caller;
    copy.to = P;
    copy.nodes = 0;
    lua_rawgeti(P, LUA_REGISTRYINDEX, call->service->ref);
    lua_getfield(P, -1, call->name);
    lua_remove(P, -2);
    if (!lua_isfunction(P, -1))
        return luaL_error(P, "the service has no function %s", call->name);
    for (i = 1; i <= call->count; ++i)
        copy_value(&copy, i, 0);
    lua_call(P, call->count, LUA_MULTRET);
    return lua_gettop(P) - 1;
}

/* Runs in the state of the caller, inside lua_pcall: copies the results of the provider. */
static int service_leave(lua_State *L)
{
    const ServiceResults *results = lua_touserdata(L, 1);
    Copy copy;
    int i;
    copy.from = results->provider;
    copy.to = L;
    copy.nodes = 0;
    for (i = 0; i < results->count; ++i)
        copy_value(&copy, results->first + i, 0);
    return results->count;
}

/* A function of a Lua service, as the caller sees it. The upvalues are the service, the name of the function and the number of
 * the callback that borrowed the service (0 for a service that the caller found with a dependency).
 *
 * The function of the provider runs on the stack of the caller. It has the work budget of the caller, and the host calls that it
 * makes use the owner of the caller. A provider that runs already (A calls B and B calls A) is refused. */
static int service_call(lua_State *L)
{
    LuaPlugin *consumer = self(L);
    LuaService *service = lua_touserdata(L, lua_upvalueindex(1));
    lua_Integer epoch = lua_tointeger(L, lua_upvalueindex(3));
    LuaPlugin *provider;
    lua_State *P;
    ServiceCall call;
    ServiceResults results;
    SvOwner saved_owner;
    char text[LOG_LINE_MAX];
    int count = lua_gettop(L), base, status;
    if (epoch && (unsigned)epoch != callback_epoch)
        return luaL_error(L, "a borrowed service works only in the callback that borrowed it");
    if (!service->used || service->owner < 1 || service->owner > SV_PLUGIN_MAX)
        return luaL_error(L, "the service is not active");
    provider = &plugins[service->owner - 1];
    P = provider->state;
    if (!P || provider->dead)
        return luaL_error(L, "the service is not active");
    if (provider->busy)
        return luaL_error(L, "the service is running already");
    if (count > SERVICE_ARGS_MAX)
        return luaL_error(L, "a service call has at most %d arguments", SERVICE_ARGS_MAX);
    if (!lua_checkstack(L, 24) || !lua_checkstack(P, 24))
        return luaL_error(L, "not enough room for a service call");
    base = lua_gettop(P);
    call.caller = L;
    call.service = service;
    call.name = lua_tostring(L, lua_upvalueindex(2));
    call.count = count;
    lua_pushcfunction(P, service_enter);
    lua_pushlightuserdata(P, &call);
    saved_owner = provider->host_owner;
    provider->host_owner = consumer->host_owner;
    ++provider->busy;
    status = lua_pcall(P, 1, LUA_MULTRET, 0);
    --provider->busy;
    provider->host_owner = saved_owner;
    lua_settop(L, count);
    if (status != LUA_OK) {
        const char *message = lua_tostring(P, -1);
        clean_text(message ? message : "(the error is not a text)", text, sizeof text);
        lua_settop(P, base);
        return luaL_error(L, "%s", text);
    }
    results.provider = P;
    results.first = base + 1;
    results.count = lua_gettop(P) - base;
    if (results.count > SERVICE_RESULTS_MAX)
        results.count = SERVICE_RESULTS_MAX;
    lua_pushcfunction(L, service_leave);
    lua_pushlightuserdata(L, &results);
    status = lua_pcall(L, 1, LUA_MULTRET, 0);
    lua_settop(P, base);
    if (status != LUA_OK)
        return lua_error(L);
    return lua_gettop(L) - count;
}

/* Pushes the table of functions of a service. Returns 1, 0 when no binding exists for a native service, or -1 when the
 * provider cannot be read now. */
static int push_handle(lua_State *L, const void *table, const char *name, uint32_t version, lua_Integer epoch)
{
    LuaService *service = service_of(table);
    size_t i;
    if (service) {
        LuaPlugin *provider = &plugins[service->owner - 1];
        lua_State *P = provider->state;
        char names[SERVICE_FUNCTIONS_MAX][SERVICE_NAME_MAX];
        int count = 0, at;
        if (!P || provider->busy || !lua_checkstack(P, 4))
            return -1;
        lua_rawgeti(P, LUA_REGISTRYINDEX, service->ref);
        lua_pushnil(P);
        while (lua_next(P, -2)) {
            if (lua_type(P, -2) == LUA_TSTRING && count < SERVICE_FUNCTIONS_MAX) {
                size_t length;
                const char *key = lua_tolstring(P, -2, &length);
                if (length < SERVICE_NAME_MAX) {
                    memcpy(names[count], key, length + 1);
                    ++count;
                }
            }
            lua_pop(P, 1);
        }
        lua_pop(P, 1);
        lua_createtable(L, 0, count);
        for (at = 0; at < count; ++at) {
            lua_pushlightuserdata(L, service);
            lua_pushstring(L, names[at]);
            lua_pushinteger(L, epoch);
            lua_pushcclosure(L, service_call, 3);
            lua_setfield(L, -2, names[at]);
        }
        return 1;
    }
    for (i = 0; i < sizeof lua_libraries / sizeof lua_libraries[0]; ++i) {
        const luaL_Reg *function;
        if (strcmp(lua_libraries[i].name, name) || lua_libraries[i].version != version)
            continue;
        lua_newtable(L);
        for (function = lua_libraries[i].functions; function->name; ++function) {
            lua_pushlightuserdata(L, (void *)table);
            lua_pushinteger(L, epoch);
            lua_pushcclosure(L, function->func, 2);
            lua_setfield(L, -2, function->name);
        }
        return 1;
    }
    return 0;
}

/* In runtime_lua_bridge.inc. */
static const SvLuaBridge *find_bridge(const SvPlugins *api, SvOwner owner, int borrow, const char *name);
static void push_bridge_handle(lua_State *L, const SvLuaBridge *bridge, lua_Integer epoch);

static int lookup_service(lua_State *L, int borrow)
{
    const SvPlugins *api = LUA_API_plugins(L);
    LuaPlugin *plugin = self(L);
    const char *name = arg_string(L, 1);
    uint32_t version = (uint32_t)arg_integer(L, 2, 1, 4294967295LL);
    const void *table = NULL;
    SvResult result;
    int pushed;
    if (borrow) {
        if (api->size < offsetof(SvPlugins, borrow) + sizeof api->borrow || !api->borrow)
            return fail(L, SV_INCOMPATIBLE);
        result = api->borrow(plugin->host_owner, name, version, &table);
    } else {
        result = api->find(plugin->host_owner, name, version, &table);
    }
    if (result != SV_OK)
        return fail(L, result);
    if (!table)
        return fail(L, SV_NOT_FOUND);
    if (!service_of(table)) {
        const SvLuaBridge *bridge = find_bridge(api, plugin->host_owner, borrow, name);
        if (bridge) {
            push_bridge_handle(L, bridge, borrow ? (lua_Integer)callback_epoch : 0);
            return 1;
        }
    }
    pushed = push_handle(L, table, name, version, borrow ? (lua_Integer)callback_epoch : 0);
    if (pushed < 0)
        return fail(L, SV_STATE);
    if (!pushed)
        return fail(L, SV_INCOMPATIBLE);
    return 1;
}
