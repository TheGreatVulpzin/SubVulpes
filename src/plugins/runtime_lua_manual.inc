/* The functions of the Lua bindings that the generator does not write. The list is tools/sdk/lua_manual.txt, and
 * tools/sdk/check_bindings.py fails when a function of the API is in no list. Each function reads its Lua arguments with the
 * helpers of runtime_lua.c, calls the API table of the plugin, and gives back Lua values. A failure gives nil, the name of the
 * result and its number, as the generated functions do. */

static void push_entities(lua_State *L, const SvEntity *items, uint32_t count)
{
    uint32_t i;
    lua_createtable(L, (int)count, 0);
    for (i = 0; i < count; ++i) {
        lua_pushinteger(L, (lua_Integer)items[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
}

static uint32_t optional_capacity(lua_State *L, int index, uint32_t most)
{
    if (lua_isnoneornil(L, index))
        return most;
    return (uint32_t)arg_integer(L, index, 1, most);
}

/* read.entities(kind [, cursor]) gives a list of references and the cursor of the next page (0 at the end). */
static int manual_read_entities(lua_State *L)
{
    const SvGameRead *api = LUA_API_read(L);
    SvEntity items[SV_ENTITY_PAGE_MAX];
    uint32_t kind = (uint32_t)arg_integer(L, 1, 0, UINT32_MAX);
    uint32_t cursor = lua_isnoneornil(L, 2) ? 0 : (uint32_t)arg_integer(L, 2, 0, UINT32_MAX);
    uint32_t count = 0, next = 0;
    SvResult result = api->entities(self(L)->host_owner, kind, cursor, items, SV_ENTITY_PAGE_MAX, &count, &next);
    if (result != SV_OK)
        return fail(L, result);
    if (count > SV_ENTITY_PAGE_MAX)
        count = SV_ENTITY_PAGE_MAX;
    push_entities(L, items, count);
    lua_pushinteger(L, next);
    return 2;
}

/* read.within(kind, center, radius [, capacity]) gives the references, the distances and a flag that is true when more records
 * matched than fit. */
static int manual_read_within(lua_State *L)
{
    const SvGameRead *api = LUA_API_read(L);
    SvEntity items[SV_ENTITY_PAGE_MAX];
    float distances[SV_ENTITY_PAGE_MAX];
    uint32_t kind = (uint32_t)arg_integer(L, 1, 0, UINT32_MAX);
    SvVector center;
    float radius;
    uint32_t capacity, count = 0, i;
    SvResult result;
    read_vector(L, 2, &center);
    radius = arg_float(L, 3);
    capacity = optional_capacity(L, 4, SV_ENTITY_PAGE_MAX);
    result = api->within(self(L)->host_owner, kind, center, radius, items, distances, capacity, &count);
    if (result != SV_OK && result != SV_LIMIT)
        return fail(L, result);
    if (count > capacity)
        count = capacity;
    push_entities(L, items, count);
    lua_createtable(L, (int)count, 0);
    for (i = 0; i < count; ++i) {
        lua_pushnumber(L, (lua_Number)distances[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    lua_pushboolean(L, result == SV_LIMIT);
    return 3;
}

static int manual_read_headline(lua_State *L)
{
    const SvGameRead *api = LUA_API_read(L);
    char text[SV_HEADLINE_BUFFER];
    uint32_t index = (uint32_t)arg_integer(L, 1, 0, UINT32_MAX);
    SvResult result;
    memset(text, 0, sizeof text);
    result = api->headline(self(L)->host_owner, index, text, sizeof text);
    if (result != SV_OK)
        return fail(L, result);
    lua_pushlstring(L, text, strnlen(text, sizeof text));
    return 1;
}

/* write.voice_play(source, file, flags, range, listener): the file is a Lua string with the bytes of a WAV file. */
static int manual_write_voice_play(lua_State *L)
{
    const SvGameWrite *api = LUA_API_write(L);
    SvEntity source = (SvEntity)arg_integer(L, 1, INT64_MIN, INT64_MAX);
    size_t length;
    const char *file = luaL_checklstring(L, 2, &length);
    uint32_t flags = (uint32_t)arg_integer(L, 3, 0, UINT32_MAX);
    float range = arg_float(L, 4);
    SvEntity listener = lua_isnoneornil(L, 5) ? 0 : (SvEntity)arg_integer(L, 5, INT64_MIN, INT64_MAX);
    SvResult result;
    if (length > UINT32_MAX)
        return luaL_error(L, "the file is too long");
    result = api->voice_play(self(L)->host_owner, source, file, (uint32_t)length, flags, range, listener);
    if (result != SV_OK)
        return fail(L, result);
    lua_pushboolean(L, 1);
    return 1;
}

/* ---- properties: the type of the value comes from the property ---- */

static int prop_type(lua_State *L, const SvGameProps *api, uint32_t id, uint32_t *type)
{
    SvPropInfo info;
    SvResult result;
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    result = api->info(self(L)->host_owner, id, &info);
    *type = info.type;
    return result;
}

static void prop_read_value(lua_State *L, int index, uint32_t type, SvValue *value)
{
    memset(value, 0, sizeof *value);
    if (type == SV_PROP_INT)
        value->i = (int32_t)arg_integer(L, index, INT32_MIN, INT32_MAX);
    else if (type == SV_PROP_FLOAT)
        value->f = arg_float(L, index);
    else
        read_vector(L, index, &value->v);
}

static int manual_props_get(lua_State *L)
{
    const SvGameProps *api = LUA_API_props(L);
    uint32_t id = (uint32_t)arg_integer(L, 1, 0, UINT32_MAX);
    SvEntity entity = (SvEntity)arg_integer(L, 2, INT64_MIN, INT64_MAX);
    uint32_t slot = (uint32_t)arg_integer(L, 3, 0, UINT32_MAX);
    uint32_t type;
    SvValue value;
    SvResult result = (SvResult)prop_type(L, api, id, &type);
    if (result != SV_OK)
        return fail(L, result);
    memset(&value, 0, sizeof value);
    result = api->get(self(L)->host_owner, id, entity, slot, &value);
    if (result != SV_OK)
        return fail(L, result);
    if (type == SV_PROP_INT)
        lua_pushinteger(L, value.i);
    else if (type == SV_PROP_FLOAT)
        lua_pushnumber(L, (lua_Number)value.f);
    else
        push_vector(L, &value.v);
    return 1;
}

static int manual_props_change(lua_State *L, int add)
{
    const SvGameProps *api = LUA_API_props(L);
    uint32_t id = (uint32_t)arg_integer(L, 1, 0, UINT32_MAX);
    SvEntity entity = (SvEntity)arg_integer(L, 2, INT64_MIN, INT64_MAX);
    uint32_t slot = (uint32_t)arg_integer(L, 3, 0, UINT32_MAX);
    uint32_t type;
    SvValue value;
    SvResult result = (SvResult)prop_type(L, api, id, &type);
    if (result != SV_OK)
        return fail(L, result);
    prop_read_value(L, 4, type, &value);
    result = add ? api->add(self(L)->host_owner, id, entity, slot, value) : api->set(self(L)->host_owner, id, entity, slot, value);
    if (result != SV_OK)
        return fail(L, result);
    lua_pushboolean(L, 1);
    return 1;
}

static int manual_props_set(lua_State *L)
{
    return manual_props_change(L, 0);
}

static int manual_props_add(lua_State *L)
{
    return manual_props_change(L, 1);
}

/* ---- AI ---- */

/* ai.street_list(position, radius [, filter [, capacity]]) gives a list of street positions, the nearest first. */
static int manual_ai_street_list(lua_State *L)
{
    const SvGameAi *api = LUA_API_ai(L);
    SvAiStreetPosition out[SV_AI_STREET_LIST_MAX];
    SvAiStreetFilter filter;
    SvVector position;
    float radius;
    uint32_t capacity, count = 0, i;
    SvResult result;
    read_vector(L, 1, &position);
    radius = arg_float(L, 2);
    capacity = optional_capacity(L, 4, SV_AI_STREET_LIST_MAX);
    memset(&filter, 0, sizeof filter);
    if (!lua_isnoneornil(L, 3))
        read_SvAiStreetFilter(L, 3, &filter);
    filter.size = sizeof filter;
    memset(out, 0, sizeof out);
    for (i = 0; i < SV_AI_STREET_LIST_MAX; ++i)
        out[i].size = sizeof out[i];
    result = api->street_list(self(L)->host_owner, position, radius, lua_isnoneornil(L, 3) ? NULL : &filter, out, capacity,
        &count);
    if (result != SV_OK)
        return fail(L, result);
    if (count > capacity)
        count = capacity;
    lua_createtable(L, (int)count, 0);
    for (i = 0; i < count; ++i) {
        push_SvAiStreetPosition(L, &out[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    return 1;
}

/* ---- engine: a value has a type tag ---- */

static void push_engine_value(lua_State *L, const SvEngineValue *value)
{
    if (value->type == SV_ENGINE_FLOAT)
        lua_pushnumber(L, (lua_Number)value->value.real);
    else if (value->type == SV_ENGINE_BOOL)
        lua_pushboolean(L, value->value.integer != 0);
    else
        lua_pushinteger(L, value->value.integer);
}

static void set_engine_field(lua_State *L, const char *name, const SvEngineValue *value)
{
    push_engine_value(L, value);
    lua_setfield(L, -2, name);
}

static int manual_engine_describe(lua_State *L)
{
    const SvGameEngine *api = LUA_API_engine(L);
    uint32_t index = (uint32_t)arg_integer(L, 1, 0, UINT32_MAX);
    uint32_t object_type = lua_isnoneornil(L, 2) ? SV_ENGINE_GLOBAL : (uint32_t)arg_integer(L, 2, 0, UINT32_MAX);
    SvEngineInfo info;
    SvResult result;
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    result = api->describe(self(L)->host_owner, index, object_type, &info);
    if (result != SV_OK)
        return fail(L, result);
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, info.index);
    lua_setfield(L, -2, "index");
    lua_pushinteger(L, info.scope);
    lua_setfield(L, -2, "scope");
    lua_pushlstring(L, info.name, strnlen(info.name, sizeof info.name));
    lua_setfield(L, -2, "name");
    lua_pushinteger(L, info.minimum.type);
    lua_setfield(L, -2, "type");
    set_engine_field(L, "minimum", &info.minimum);
    set_engine_field(L, "maximum", &info.maximum);
    set_engine_field(L, "default", &info.default_value);
    return 1;
}

/* engine.get(name [, object_type]) and engine.set(name, value [, object_type]). A parameter that is not per type uses
 * SV_ENGINE_GLOBAL. */
static int manual_engine_get(lua_State *L)
{
    const SvGameEngine *api = LUA_API_engine(L);
    const char *name = arg_string(L, 1);
    uint32_t object_type = lua_isnoneornil(L, 2) ? SV_ENGINE_GLOBAL : (uint32_t)arg_integer(L, 2, 0, UINT32_MAX);
    SvEngineValue value;
    SvResult result;
    memset(&value, 0, sizeof value);
    value.size = sizeof value;
    result = api->get(self(L)->host_owner, name, object_type, &value);
    if (result != SV_OK)
        return fail(L, result);
    push_engine_value(L, &value);
    return 1;
}

static int manual_engine_set(lua_State *L)
{
    const SvGameEngine *api = LUA_API_engine(L);
    const char *name = arg_string(L, 1);
    uint32_t object_type = lua_isnoneornil(L, 3) ? SV_ENGINE_GLOBAL : (uint32_t)arg_integer(L, 3, 0, UINT32_MAX);
    SvEngineValue value;
    SvResult result;
    /* The type of the parameter comes from the game. */
    memset(&value, 0, sizeof value);
    value.size = sizeof value;
    result = api->get(self(L)->host_owner, name, object_type, &value);
    if (result != SV_OK)
        return fail(L, result);
    if (value.type == SV_ENGINE_FLOAT) {
        value.value.real = arg_float(L, 2);
    } else if (value.type == SV_ENGINE_BOOL && lua_type(L, 2) == LUA_TBOOLEAN) {
        value.value.integer = lua_toboolean(L, 2) ? 1 : 0;
    } else {
        value.value.integer = (int32_t)arg_integer(L, 2, INT32_MIN, INT32_MAX);
    }
    result = api->set(self(L)->host_owner, name, object_type, &value);
    if (result != SV_OK)
        return fail(L, result);
    lua_pushboolean(L, 1);
    return 1;
}

/* ---- config and console: text out ---- */

static int manual_config_get_text(lua_State *L)
{
    const SvConfig *api = LUA_API_config(L);
    const char *key = arg_string(L, 1);
    char text[SV_CONFIG_TEXT_MAX + 1];
    SvResult result;
    memset(text, 0, sizeof text);
    result = api->get_text(self(L)->host_owner, key, text, sizeof text);
    if (result != SV_OK)
        return fail(L, result);
    lua_pushlstring(L, text, strnlen(text, sizeof text));
    return 1;
}

/* console.execute(line) gives the reply and a flag that is true when the reply was cut. */
static int manual_console_execute(lua_State *L)
{
    const SvConsole *api = LUA_API_console(L);
    const char *line = arg_string(L, 1);
    char reply[SV_CONSOLE_TEXT_MAX + 1];
    uint32_t length = 0;
    SvResult result;
    memset(reply, 0, sizeof reply);
    result = api->execute(self(L)->host_owner, line, reply, sizeof reply, &length);
    if (result != SV_OK && result != SV_LIMIT)
        return fail(L, result);
    if (length >= sizeof reply)
        length = sizeof reply - 1;
    lua_pushlstring(L, reply, length);
    lua_pushboolean(L, result == SV_LIMIT);
    return 2;
}

/* ---- storage: the values are Lua strings ---- */

static uint32_t storage_scope(lua_State *L, int index)
{
    static const char *const names[] = { "session", "account", "server", "entity", NULL };
    static const uint32_t scopes[] = { SV_STORAGE_SESSION, SV_STORAGE_ACCOUNT, SV_STORAGE_SERVER, SV_STORAGE_ENTITY };
    if (lua_type(L, index) == LUA_TSTRING)
        return scopes[luaL_checkoption(L, index, NULL, names)];
    return (uint32_t)arg_integer(L, index, 1, 4);
}

static void storage_key(lua_State *L, SvStorageKey *key, int scope, int name, int subject)
{
    memset(key, 0, sizeof *key);
    key->size = sizeof *key;
    key->scope = storage_scope(L, scope);
    arg_text(L, name, key->name, sizeof key->name);
    key->subject = lua_isnoneornil(L, subject) ? 0 : (SvEntity)arg_integer(L, subject, INT64_MIN, INT64_MAX);
}

/* storage.get(scope, name [, subject]) gives the string. Scope is "session", "account", "server" or "entity". */
static int manual_storage_get(lua_State *L)
{
    const SvGameStorage *api = LUA_API_storage(L);
    SvStorageKey key;
    SvStorageValue value;
    SvResult result;
    storage_key(L, &key, 1, 2, 3);
    memset(&value, 0, sizeof value);
    value.size = sizeof value;
    result = api->get(self(L)->host_owner, &key, &value);
    if (result != SV_OK)
        return fail(L, result);
    if (value.length > SV_STORAGE_VALUE_MAX)
        value.length = SV_STORAGE_VALUE_MAX;
    lua_pushlstring(L, (const char *)value.bytes, value.length);
    return 1;
}

/* storage.put(scope, name, value [, subject]) */
static int manual_storage_put(lua_State *L)
{
    const SvGameStorage *api = LUA_API_storage(L);
    SvStorageKey key;
    SvStorageValue value;
    size_t length;
    const char *bytes = luaL_checklstring(L, 3, &length);
    SvResult result;
    if (length > SV_STORAGE_VALUE_MAX)
        return luaL_error(L, "a value has at most %d bytes", (int)SV_STORAGE_VALUE_MAX);
    storage_key(L, &key, 1, 2, 4);
    memset(&value, 0, sizeof value);
    value.size = sizeof value;
    value.length = (uint32_t)length;
    memcpy(value.bytes, bytes, length);
    result = api->put(self(L)->host_owner, &key, &value);
    if (result != SV_OK)
        return fail(L, result);
    lua_pushboolean(L, 1);
    return 1;
}

/* storage.erase(scope, name [, subject]) */
static int manual_storage_erase(lua_State *L)
{
    const SvGameStorage *api = LUA_API_storage(L);
    SvStorageKey key;
    SvResult result;
    storage_key(L, &key, 1, 2, 3);
    result = api->erase(self(L)->host_owner, &key);
    if (result != SV_OK)
        return fail(L, result);
    lua_pushboolean(L, 1);
    return 1;
}

/* plugins.provide(name, version, functions): offers a table of functions to the plugins that depend on this one. */
static int manual_plugins_provide(lua_State *L)
{
    const SvPlugins *api = LUA_API_plugins(L);
    LuaPlugin *plugin = self(L);
    const char *name = arg_string(L, 1);
    uint32_t version = (uint32_t)arg_integer(L, 2, 1, 4294967295LL);
    LuaService *service = NULL;
    SvResult result;
    int count = 0, ref;
    size_t i;
    luaL_checktype(L, 3, LUA_TTABLE);
    own_only(L, plugin);
    lua_pushnil(L);
    while (lua_next(L, 3)) {
        size_t length;
        if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TFUNCTION)
            luaL_error(L, "a service is a table with text names and functions");
        lua_tolstring(L, -2, &length);
        if (length >= SERVICE_NAME_MAX || ++count > SERVICE_FUNCTIONS_MAX)
            luaL_error(L, "a service has at most %d functions, and a name has at most %d bytes", SERVICE_FUNCTIONS_MAX,
                       SERVICE_NAME_MAX - 1);
        lua_pop(L, 1);
    }
    for (i = 0; i < SV_PLUGINS_API_MAX && !service; ++i)
        if (!services[i].used && !services[i].size)
            service = &services[i];
    if (!service)
        return fail(L, SV_LIMIT);
    lua_pushvalue(L, 3);
    ref = luaL_ref(L, LUA_REGISTRYINDEX);
    service->size = sizeof *service;
    service->version = version;
    service->owner = plugin->owner;
    service->ref = ref;
    result = api->provide(plugin->owner, name, version, service);
    if (result != SV_OK) {
        luaL_unref(L, LUA_REGISTRYINDEX, ref);
        memset(service, 0, sizeof *service);
        return fail(L, result);
    }
    service->used = 1;
    lua_pushboolean(L, 1);
    return 1;
}

/* plugins.find(name, version): the service of a plugin that this plugin depends on. It stays valid while this plugin is active. */
static int manual_plugins_find(lua_State *L)
{
    return lookup_service(L, 0);
}

/* plugins.borrow(name, version): an optional service, with no dependency. It is valid only in the same callback. */
static int manual_plugins_borrow(lua_State *L)
{
    return lookup_service(L, 1);
}
