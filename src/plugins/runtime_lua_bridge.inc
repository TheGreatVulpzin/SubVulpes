/* The Lua bridge of a native library (sv_lua_bridge.h). The library offers a table with the names of its functions and one "call"
 * function. This code copies the Lua arguments into a pool of plain C values, gives the library the functions to read them, and
 * copies the results back into Lua after "call" returns. A Lua error never happens while library code runs, because the library
 * only sees the pool. */

#define BR_VALUES_START 64
#define BR_VALUES_MAX 4096
#define BR_TEXT_POOL (128u * 1024u)
#define BR_DEPTH_MAX SERVICE_DEPTH_MAX
#define BR_ERROR_MAX 200

enum { BR_NO_KEY = 0, BR_TEXT_KEY = 1, BR_INTEGER_KEY = 2 };

typedef struct {
    uint32_t kind;
    int64_t integer;       /* An integer, or 0 and 1 for a boolean. */
    double number;
    uint32_t text, length; /* A text, in the text pool. */
    uint32_t first, last;  /* A table: the first and the last child, as index + 1. 0 is none. */
    uint32_t next;         /* The next child of the parent, as index + 1. */
    uint32_t array_count;  /* A table: the number of appended elements. */
    uint32_t key_kind;
    uint32_t key_text, key_length;
    int64_t key_integer;
    uint32_t depth;
} BrValue;

typedef struct {
    BrValue *values;
    uint32_t count, capacity;
    char *text;
    uint32_t text_used;
    uint32_t results[SV_LUA_BRIDGE_RESULTS_MAX];
    uint32_t result_count;
    int has_error;
    char error[BR_ERROR_MAX + 1];
} BrCall;

static int br_open(BrCall *call, uint32_t roots)
{
    memset(call, 0, sizeof *call);
    call->capacity = BR_VALUES_START > roots ? BR_VALUES_START : roots;
    call->values = calloc(call->capacity, sizeof *call->values);
    call->text = malloc(BR_TEXT_POOL);
    if (!call->values || !call->text) {
        free(call->values);
        free(call->text);
        return 0;
    }
    call->count = roots;
    return 1;
}

static void br_close(BrCall *call)
{
    free(call->values);
    free(call->text);
}

static BrValue *br_value(const BrCall *call, uint32_t slot)
{
    return slot < call->count ? &call->values[slot] : NULL;
}

/* A new value. The pointers of the pool can move, so the code uses the index. */
static SvResult br_new(BrCall *call, uint32_t *out)
{
    if (call->count >= call->capacity) {
        uint32_t capacity = call->capacity * 2;
        BrValue *values;
        if (capacity > BR_VALUES_MAX)
            capacity = BR_VALUES_MAX;
        if (call->count >= capacity)
            return SV_LIMIT;
        values = realloc(call->values, capacity * sizeof *values);
        if (!values)
            return SV_LIMIT;
        memset(values + call->capacity, 0, (capacity - call->capacity) * sizeof *values);
        call->values = values;
        call->capacity = capacity;
    }
    *out = call->count++;
    return SV_OK;
}

/* A text in the pool. The text pool never moves, so a pointer that a function gave out stays valid. */
static SvResult br_store(BrCall *call, const char *text, size_t length, uint32_t *offset)
{
    if (length > BR_TEXT_POOL || call->text_used + length + 1 > BR_TEXT_POOL)
        return SV_LIMIT;
    *offset = call->text_used;
    memcpy(call->text + call->text_used, text, length);
    call->text[call->text_used + length] = 0;
    call->text_used += (uint32_t)length + 1;
    return SV_OK;
}

/* A child of a table. The key is set by the caller. */
static SvResult br_child(BrCall *call, uint32_t table, uint32_t *out)
{
    uint32_t child;
    SvResult result = br_new(call, &child);
    if (result != SV_OK)
        return result;
    call->values[child].depth = call->values[table].depth + 1;
    if (call->values[table].last)
        call->values[call->values[table].last - 1].next = child + 1;
    else
        call->values[table].first = child + 1;
    call->values[table].last = child + 1;
    *out = child;
    return SV_OK;
}

/* ---- Lua to the pool. A problem is the text of an error, and the caller raises it after it frees the pool. */

static const char *br_import(lua_State *L, int index, BrCall *call, uint32_t node, uint32_t *nodes)
{
    index = lua_absindex(L, index);
    if (++*nodes > SERVICE_NODES_MAX)
        return "a table for a library has too many values";
    switch (lua_type(L, index)) {
    case LUA_TNIL:
        call->values[node].kind = SV_LUA_NIL;
        return NULL;
    case LUA_TBOOLEAN:
        call->values[node].kind = SV_LUA_BOOLEAN;
        call->values[node].integer = lua_toboolean(L, index) ? 1 : 0;
        return NULL;
    case LUA_TNUMBER:
        if (lua_isinteger(L, index)) {
            call->values[node].kind = SV_LUA_INTEGER;
            call->values[node].integer = (int64_t)lua_tointeger(L, index);
        } else {
            call->values[node].kind = SV_LUA_NUMBER;
            call->values[node].number = (double)lua_tonumber(L, index);
        }
        return NULL;
    case LUA_TSTRING: {
        size_t length;
        const char *text = lua_tolstring(L, index, &length);
        uint32_t offset;
        if (length > SERVICE_TEXT_MAX)
            return "a text for a library is too long";
        if (br_store(call, text, length, &offset) != SV_OK)
            return "a library call has too much text";
        call->values[node].kind = SV_LUA_TEXT;
        call->values[node].text = offset;
        call->values[node].length = (uint32_t)length;
        return NULL;
    }
    case LUA_TTABLE: {
        const char *problem = NULL;
        if (call->values[node].depth >= BR_DEPTH_MAX)
            return "a table for a library has too many levels";
        if (!lua_checkstack(L, 4))
            return "a table for a library is too deep";
        call->values[node].kind = SV_LUA_TABLE;
        lua_pushnil(L);
        while (lua_next(L, index)) {
            uint32_t child, offset;
            int key_type = lua_type(L, -2);
            if (br_child(call, node, &child) != SV_OK) {
                lua_pop(L, 2);
                return "a table for a library has too many values";
            }
            if (key_type == LUA_TSTRING) {
                size_t length;
                const char *key = lua_tolstring(L, -2, &length);
                if (length > SV_LUA_BRIDGE_TEXT_MAX || br_store(call, key, length, &offset) != SV_OK) {
                    lua_pop(L, 2);
                    return "a key of a table for a library is too long";
                }
                call->values[child].key_kind = BR_TEXT_KEY;
                call->values[child].key_text = offset;
                call->values[child].key_length = (uint32_t)length;
            } else if (key_type == LUA_TNUMBER && lua_isinteger(L, -2)) {
                call->values[child].key_kind = BR_INTEGER_KEY;
                call->values[child].key_integer = (int64_t)lua_tointeger(L, -2);
            } else {
                lua_pop(L, 2);
                return "a table for a library has only text and integer keys";
            }
            problem = br_import(L, -1, call, child, nodes);
            if (problem) {
                lua_pop(L, 2);
                return problem;
            }
            lua_pop(L, 1);
        }
        return NULL;
    }
    default:
        return "only nil, booleans, numbers, texts and tables can go to a library";
    }
}

/* ---- The pool to Lua. It runs inside lua_pcall, so a memory error leaves no pool behind. */

static void br_export_value(lua_State *L, const BrCall *call, uint32_t slot)
{
    const BrValue *value = &call->values[slot];
    switch (value->kind) {
    case SV_LUA_BOOLEAN:
        lua_pushboolean(L, value->integer != 0);
        break;
    case SV_LUA_INTEGER:
        lua_pushinteger(L, (lua_Integer)value->integer);
        break;
    case SV_LUA_NUMBER:
        lua_pushnumber(L, (lua_Number)value->number);
        break;
    case SV_LUA_TEXT:
        lua_pushlstring(L, call->text + value->text, value->length);
        break;
    case SV_LUA_TABLE: {
        uint32_t child = value->first;
        lua_newtable(L);
        while (child) {
            const BrValue *entry = &call->values[child - 1];
            if (entry->key_kind == BR_TEXT_KEY)
                lua_pushlstring(L, call->text + entry->key_text, entry->key_length);
            else
                lua_pushinteger(L, (lua_Integer)entry->key_integer);
            br_export_value(L, call, child - 1);
            lua_rawset(L, -3);
            child = entry->next;
        }
        break;
    }
    default:
        lua_pushnil(L);
    }
}

static int br_export(lua_State *L)
{
    const BrCall *call = lua_touserdata(L, 1);
    uint32_t i;
    luaL_checkstack(L, 3 * (int)(BR_DEPTH_MAX + 2) + SV_LUA_BRIDGE_RESULTS_MAX, "the results of a library");
    if (!call->result_count) {
        lua_pushboolean(L, 1);
        return 1;
    }
    for (i = 0; i < call->result_count; ++i)
        br_export_value(L, call, call->results[i]);
    return (int)call->result_count;
}

/* ---- The functions that the library calls. */

static BrCall *br_of(const SvLuaValues *values)
{
    return values->context;
}

static uint32_t SV_CALL bv_kind(const SvLuaValues *values, uint32_t slot)
{
    const BrValue *value = br_value(br_of(values), slot);
    return value ? value->kind : SV_LUA_NIL;
}

static SvResult SV_CALL bv_to_integer(const SvLuaValues *values, uint32_t slot, int64_t *out)
{
    const BrValue *value = br_value(br_of(values), slot);
    if (!value || !out)
        return SV_INVALID;
    if (value->kind == SV_LUA_INTEGER) {
        *out = value->integer;
        return SV_OK;
    }
    if (value->kind == SV_LUA_NUMBER && value->number == floor(value->number) && fabs(value->number) < 9.0e18) {
        *out = (int64_t)value->number;
        return SV_OK;
    }
    return SV_INVALID;
}

static SvResult SV_CALL bv_to_number(const SvLuaValues *values, uint32_t slot, double *out)
{
    const BrValue *value = br_value(br_of(values), slot);
    if (!value || !out)
        return SV_INVALID;
    if (value->kind == SV_LUA_INTEGER) {
        *out = (double)value->integer;
        return SV_OK;
    }
    if (value->kind == SV_LUA_NUMBER && isfinite(value->number)) {
        *out = value->number;
        return SV_OK;
    }
    return SV_INVALID;
}

static SvResult SV_CALL bv_to_boolean(const SvLuaValues *values, uint32_t slot, int *out)
{
    const BrValue *value = br_value(br_of(values), slot);
    if (!value || !out || value->kind != SV_LUA_BOOLEAN)
        return SV_INVALID;
    *out = (int)value->integer;
    return SV_OK;
}

static SvResult SV_CALL bv_to_text(const SvLuaValues *values, uint32_t slot, const char **text, uint32_t *length)
{
    const BrCall *call = br_of(values);
    const BrValue *value = br_value(call, slot);
    if (!value || !text || !length || value->kind != SV_LUA_TEXT || value->length > SV_LUA_BRIDGE_TEXT_MAX ||
        memchr(call->text + value->text, 0, value->length))
        return SV_INVALID;
    *text = call->text + value->text;
    *length = value->length;
    return SV_OK;
}

static SvResult SV_CALL bv_field(const SvLuaValues *values, uint32_t slot, const char *name, uint32_t *out)
{
    const BrCall *call = br_of(values);
    const BrValue *table = br_value(call, slot);
    size_t length = name ? strlen(name) : 0;
    uint32_t child;
    if (!table || !out || !length || table->kind != SV_LUA_TABLE)
        return SV_INVALID;
    for (child = table->first; child; child = call->values[child - 1].next) {
        const BrValue *entry = &call->values[child - 1];
        if (entry->key_kind == BR_TEXT_KEY && entry->key_length == length &&
            !memcmp(call->text + entry->key_text, name, length)) {
            if (entry->kind == SV_LUA_NIL)
                return SV_NOT_FOUND;
            *out = child - 1;
            return SV_OK;
        }
    }
    return SV_NOT_FOUND;
}

static SvResult SV_CALL bv_element(const SvLuaValues *values, uint32_t slot, uint32_t index, uint32_t *out)
{
    const BrCall *call = br_of(values);
    const BrValue *table = br_value(call, slot);
    uint32_t child;
    if (!table || !out || !index || table->kind != SV_LUA_TABLE)
        return SV_INVALID;
    for (child = table->first; child; child = call->values[child - 1].next) {
        const BrValue *entry = &call->values[child - 1];
        if (entry->key_kind == BR_INTEGER_KEY && entry->key_integer == (int64_t)index) {
            if (entry->kind == SV_LUA_NIL)
                return SV_NOT_FOUND;
            *out = child - 1;
            return SV_OK;
        }
    }
    return SV_NOT_FOUND;
}

static SvResult SV_CALL bv_length(const SvLuaValues *values, uint32_t slot, uint32_t *out)
{
    uint32_t n = 0, found;
    if (!out || !br_value(br_of(values), slot) || br_value(br_of(values), slot)->kind != SV_LUA_TABLE)
        return SV_INVALID;
    while (n < BR_VALUES_MAX && bv_element(values, slot, n + 1, &found) == SV_OK)
        ++n;
    *out = n;
    return SV_OK;
}

static SvResult SV_CALL bv_new_table(const SvLuaValues *values, uint32_t *out)
{
    BrCall *call = br_of(values);
    uint32_t slot;
    SvResult result;
    if (!out)
        return SV_INVALID;
    result = br_new(call, &slot);
    if (result != SV_OK)
        return result;
    call->values[slot].kind = SV_LUA_TABLE;
    *out = slot;
    return SV_OK;
}

/* A new member of a table with a value. A name makes a field, and no name appends to the list. */
static SvResult br_put(BrCall *call, uint32_t table, const char *name, int append, uint32_t kind, int64_t integer, double number,
                       const char *text, uint32_t *out)
{
    BrValue *parent = br_value(call, table);
    uint32_t key_offset = 0, text_offset = 0, child;
    size_t key_length = (!append && name) ? strlen(name) : 0, text_length = text ? strlen(text) : 0;
    SvResult result;
    if (!parent || parent->kind != SV_LUA_TABLE)
        return SV_INVALID;
    if (!append && (!key_length || key_length > SV_LUA_BRIDGE_TEXT_MAX))
        return SV_INVALID;
    if (kind == SV_LUA_TEXT && (!text || text_length > SERVICE_TEXT_MAX))
        return SV_INVALID;
    if (kind == SV_LUA_NUMBER && !isfinite(number))
        return SV_INVALID;
    if (kind == SV_LUA_TABLE && parent->depth + 1 >= BR_DEPTH_MAX)
        return SV_LIMIT;
    if (!append) {
        result = br_store(call, name, key_length, &key_offset);
        if (result != SV_OK)
            return result;
    }
    if (kind == SV_LUA_TEXT) {
        result = br_store(call, text, text_length, &text_offset);
        if (result != SV_OK)
            return result;
    }
    result = br_child(call, table, &child);
    if (result != SV_OK)
        return result;
    if (append) {
        call->values[child].key_kind = BR_INTEGER_KEY;
        call->values[child].key_integer = ++call->values[table].array_count;
    } else {
        call->values[child].key_kind = BR_TEXT_KEY;
        call->values[child].key_text = key_offset;
        call->values[child].key_length = (uint32_t)key_length;
    }
    call->values[child].kind = kind;
    call->values[child].integer = integer;
    call->values[child].number = number;
    call->values[child].text = text_offset;
    call->values[child].length = (uint32_t)text_length;
    if (out)
        *out = child;
    return SV_OK;
}

static SvResult SV_CALL bv_set_boolean(const SvLuaValues *values, uint32_t table, const char *name, int value)
{
    return br_put(br_of(values), table, name, 0, SV_LUA_BOOLEAN, value ? 1 : 0, 0, NULL, NULL);
}

static SvResult SV_CALL bv_set_integer(const SvLuaValues *values, uint32_t table, const char *name, int64_t value)
{
    return br_put(br_of(values), table, name, 0, SV_LUA_INTEGER, value, 0, NULL, NULL);
}

static SvResult SV_CALL bv_set_number(const SvLuaValues *values, uint32_t table, const char *name, double value)
{
    return br_put(br_of(values), table, name, 0, SV_LUA_NUMBER, 0, value, NULL, NULL);
}

static SvResult SV_CALL bv_set_text(const SvLuaValues *values, uint32_t table, const char *name, const char *text)
{
    return br_put(br_of(values), table, name, 0, SV_LUA_TEXT, 0, 0, text, NULL);
}

static SvResult SV_CALL bv_set_table(const SvLuaValues *values, uint32_t table, const char *name, uint32_t *out)
{
    return out ? br_put(br_of(values), table, name, 0, SV_LUA_TABLE, 0, 0, NULL, out) : SV_INVALID;
}

static SvResult SV_CALL bv_append_boolean(const SvLuaValues *values, uint32_t table, int value)
{
    return br_put(br_of(values), table, NULL, 1, SV_LUA_BOOLEAN, value ? 1 : 0, 0, NULL, NULL);
}

static SvResult SV_CALL bv_append_integer(const SvLuaValues *values, uint32_t table, int64_t value)
{
    return br_put(br_of(values), table, NULL, 1, SV_LUA_INTEGER, value, 0, NULL, NULL);
}

static SvResult SV_CALL bv_append_number(const SvLuaValues *values, uint32_t table, double value)
{
    return br_put(br_of(values), table, NULL, 1, SV_LUA_NUMBER, 0, value, NULL, NULL);
}

static SvResult SV_CALL bv_append_text(const SvLuaValues *values, uint32_t table, const char *text)
{
    return br_put(br_of(values), table, NULL, 1, SV_LUA_TEXT, 0, 0, text, NULL);
}

static SvResult SV_CALL bv_append_table(const SvLuaValues *values, uint32_t table, uint32_t *out)
{
    return out ? br_put(br_of(values), table, NULL, 1, SV_LUA_TABLE, 0, 0, NULL, out) : SV_INVALID;
}

/* A result is a value of its own, and "return_table" uses a table that exists already. */
static SvResult br_result(BrCall *call, uint32_t kind, int64_t integer, double number, const char *text)
{
    uint32_t slot, offset = 0;
    size_t length = text ? strlen(text) : 0;
    SvResult result;
    if (call->result_count >= SV_LUA_BRIDGE_RESULTS_MAX)
        return SV_LIMIT;
    if (kind == SV_LUA_NUMBER && !isfinite(number))
        return SV_INVALID;
    if (kind == SV_LUA_TEXT) {
        if (!text || length > SERVICE_TEXT_MAX)
            return SV_INVALID;
        result = br_store(call, text, length, &offset);
        if (result != SV_OK)
            return result;
    }
    result = br_new(call, &slot);
    if (result != SV_OK)
        return result;
    call->values[slot].kind = kind;
    call->values[slot].integer = integer;
    call->values[slot].number = number;
    call->values[slot].text = offset;
    call->values[slot].length = (uint32_t)length;
    call->results[call->result_count++] = slot;
    return SV_OK;
}

static SvResult SV_CALL bv_return_nil(const SvLuaValues *values)
{
    return br_result(br_of(values), SV_LUA_NIL, 0, 0, NULL);
}

static SvResult SV_CALL bv_return_boolean(const SvLuaValues *values, int value)
{
    return br_result(br_of(values), SV_LUA_BOOLEAN, value ? 1 : 0, 0, NULL);
}

static SvResult SV_CALL bv_return_integer(const SvLuaValues *values, int64_t value)
{
    return br_result(br_of(values), SV_LUA_INTEGER, value, 0, NULL);
}

static SvResult SV_CALL bv_return_number(const SvLuaValues *values, double value)
{
    return br_result(br_of(values), SV_LUA_NUMBER, 0, value, NULL);
}

static SvResult SV_CALL bv_return_text(const SvLuaValues *values, const char *text)
{
    return br_result(br_of(values), SV_LUA_TEXT, 0, 0, text);
}

static SvResult SV_CALL bv_return_table(const SvLuaValues *values, uint32_t table)
{
    BrCall *call = br_of(values);
    const BrValue *value = br_value(call, table);
    if (!value || value->kind != SV_LUA_TABLE)
        return SV_INVALID;
    if (call->result_count >= SV_LUA_BRIDGE_RESULTS_MAX)
        return SV_LIMIT;
    call->results[call->result_count++] = table;
    return SV_OK;
}

static SvResult SV_CALL bv_fail(const SvLuaValues *values, const char *text)
{
    BrCall *call = br_of(values);
    if (!text)
        return SV_INVALID;
    strncpy(call->error, text, BR_ERROR_MAX);
    call->error[BR_ERROR_MAX] = 0;
    call->has_error = 1;
    return SV_OK;
}

static void br_fill(SvLuaValues *values, BrCall *call, uint32_t argc)
{
    memset(values, 0, sizeof *values);
    values->size = sizeof *values;
    values->version = SV_LUA_BRIDGE_VERSION;
    values->argc = argc;
    values->context = call;
    values->kind = bv_kind;
    values->to_integer = bv_to_integer;
    values->to_number = bv_to_number;
    values->to_boolean = bv_to_boolean;
    values->to_text = bv_to_text;
    values->field = bv_field;
    values->element = bv_element;
    values->length = bv_length;
    values->new_table = bv_new_table;
    values->set_boolean = bv_set_boolean;
    values->set_integer = bv_set_integer;
    values->set_number = bv_set_number;
    values->set_text = bv_set_text;
    values->set_table = bv_set_table;
    values->append_boolean = bv_append_boolean;
    values->append_integer = bv_append_integer;
    values->append_number = bv_append_number;
    values->append_text = bv_append_text;
    values->append_table = bv_append_table;
    values->return_nil = bv_return_nil;
    values->return_boolean = bv_return_boolean;
    values->return_integer = bv_return_integer;
    values->return_number = bv_return_number;
    values->return_text = bv_return_text;
    values->return_table = bv_return_table;
    values->fail = bv_fail;
}

/* A function of a bridge, as the Lua plugin sees it. The upvalues are the bridge, the number of the callback that borrowed it (0
 * for a service that was found with a dependency) and the index of the function. */
static int bridge_call(lua_State *L)
{
    LuaPlugin *plugin = self(L);
    const SvLuaBridge *bridge = lua_touserdata(L, lua_upvalueindex(1));
    lua_Integer epoch = lua_tointeger(L, lua_upvalueindex(2));
    uint32_t index = (uint32_t)lua_tointeger(L, lua_upvalueindex(3));
    int argc = lua_gettop(L), i, status;
    uint32_t nodes = 0;
    BrCall call;
    SvLuaValues values;
    SvResult result;
    const char *problem = NULL;
    char text[LOG_LINE_MAX];
    if (epoch && (unsigned)epoch != callback_epoch)
        return luaL_error(L, "a borrowed service works only in the callback that borrowed it");
    if (argc > SERVICE_ARGS_MAX)
        return luaL_error(L, "a call has at most %d arguments", SERVICE_ARGS_MAX);
    if (!lua_checkstack(L, 24))
        return luaL_error(L, "not enough room for a call");
    if (!br_open(&call, (uint32_t)argc))
        return luaL_error(L, "not enough memory for a call");
    for (i = 0; i < argc && !problem; ++i)
        problem = br_import(L, i + 1, &call, (uint32_t)i, &nodes);
    if (problem) {
        br_close(&call);
        return luaL_error(L, "%s", problem);
    }
    br_fill(&values, &call, (uint32_t)argc);
    result = bridge->call(plugin->host_owner, index, &values);
    if (call.has_error) {
        clean_text(call.error, text, sizeof text);
        br_close(&call);
        return luaL_error(L, "%s", text);
    }
    if (result != SV_OK) {
        br_close(&call);
        return fail(L, result);
    }
    lua_pushcfunction(L, br_export);
    lua_pushlightuserdata(L, &call);
    status = lua_pcall(L, 1, LUA_MULTRET, 0);
    br_close(&call);
    if (status != LUA_OK)
        return lua_error(L);
    return lua_gettop(L) - argc;
}

/* The bridge of a service, or NULL when the library has none. The lookup uses the same call that found the service. */
static const SvLuaBridge *find_bridge(const SvPlugins *api, SvOwner owner, int borrow, const char *name)
{
    char bridge_name[SERVICE_NAME_MAX + 8];
    const SvLuaBridge *bridge;
    const void *table = NULL;
    SvResult result;
    uint32_t i;
    if (strlen(name) + 5 > sizeof bridge_name)
        return NULL;
    snprintf(bridge_name, sizeof bridge_name, "%s.lua", name);
    result = borrow ? api->borrow(owner, bridge_name, SV_LUA_BRIDGE_VERSION, &table)
                    : api->find(owner, bridge_name, SV_LUA_BRIDGE_VERSION, &table);
    if (result != SV_OK || !table || service_of(table))
        return NULL;
    bridge = table;
    if (bridge->size < sizeof *bridge || bridge->version != SV_LUA_BRIDGE_VERSION || !bridge->call || !bridge->names ||
        !bridge->count || bridge->count > SV_LUA_BRIDGE_FUNCTIONS_MAX)
        return NULL;
    for (i = 0; i < bridge->count; ++i) {
        const char *at = bridge->names[i];
        size_t length = at ? strlen(at) : 0, k;
        if (!length || length > SV_LUA_BRIDGE_NAME_MAX)
            return NULL;
        for (k = 0; k < length; ++k)
            if (!((at[k] >= 'a' && at[k] <= 'z') || (at[k] >= 'A' && at[k] <= 'Z') || (at[k] >= '0' && at[k] <= '9') ||
                  at[k] == '_'))
                return NULL;
    }
    return bridge;
}

static void push_bridge_handle(lua_State *L, const SvLuaBridge *bridge, lua_Integer epoch)
{
    uint32_t i;
    lua_createtable(L, 0, (int)bridge->count);
    for (i = 0; i < bridge->count; ++i) {
        lua_pushlightuserdata(L, (void *)bridge);
        lua_pushinteger(L, epoch);
        lua_pushinteger(L, (lua_Integer)i);
        lua_pushcclosure(L, bridge_call, 3);
        lua_setfield(L, -2, bridge->names[i]);
    }
}
