#ifndef SV_LUA_BRIDGE_H
#define SV_LUA_BRIDGE_H

#include "sv_plugin.h"

/* The Lua bridge of a native library. See docs/sdk-lua-bridge.md.
 *
 * A library that wants Lua plugins to call it offers a second API with the name ID.lua (the plugin ID, a dot and "lua"). The table
 * is SvLuaBridge. The server asks it for the names of the functions, and it calls "call" when a Lua plugin calls one of them. The
 * tools/sdk/gen_bridge.py generator writes the code of "call" from the header of the library. */
#define SV_LUA_BRIDGE_VERSION 1u
#define SV_LUA_BRIDGE_FUNCTIONS_MAX 64u
#define SV_LUA_BRIDGE_NAME_MAX 63u
#define SV_LUA_BRIDGE_RESULTS_MAX 8u
#define SV_LUA_BRIDGE_TEXT_MAX 4096u

enum {
    SV_LUA_NIL = 0,
    SV_LUA_BOOLEAN = 1,
    SV_LUA_INTEGER = 2,
    SV_LUA_NUMBER = 3,
    SV_LUA_TEXT = 4,
    SV_LUA_TABLE = 5
};

#pragma pack(push, 8)
typedef struct SvLuaValues SvLuaValues;

/* The values of one call. A slot is a number that names a value. The arguments are the slots 0 to argc - 1, and the other slots
 * come from "field", "element" and the "new" and "set" functions. A slot and a text pointer stay valid until "call" returns. The
 * server copies every value, so the library never holds a Lua object, and a Lua error never crosses the code of the library.
 *
 * Every function takes the SvLuaValues that "call" received as its first argument. A bad slot, a wrong kind or a value out of
 * range gives SV_INVALID. A missing field gives SV_NOT_FOUND. A full pool of values gives SV_LIMIT. */
struct SvLuaValues {
    uint32_t size, version;
    uint32_t argc;
    void *context;
    uint32_t (SV_CALL *kind)(const SvLuaValues *values, uint32_t slot);
    /* An integer, or a number that has an exact integer value. */
    SvResult (SV_CALL *to_integer)(const SvLuaValues *values, uint32_t slot, int64_t *out);
    /* An integer or a number. The value is finite. */
    SvResult (SV_CALL *to_number)(const SvLuaValues *values, uint32_t slot, double *out);
    SvResult (SV_CALL *to_boolean)(const SvLuaValues *values, uint32_t slot, int *out);
    /* A text of at most SV_LUA_BRIDGE_TEXT_MAX bytes with no zero byte. The text ends with a zero byte. */
    SvResult (SV_CALL *to_text)(const SvLuaValues *values, uint32_t slot, const char **text, uint32_t *length);
    /* A field of a table, by name. The slot of a field that is nil is SV_NOT_FOUND. */
    SvResult (SV_CALL *field)(const SvLuaValues *values, uint32_t slot, const char *name, uint32_t *out);
    /* An element of a list. The index starts at 1. */
    SvResult (SV_CALL *element)(const SvLuaValues *values, uint32_t slot, uint32_t index, uint32_t *out);
    /* The length of a list: the largest N such that the elements 1 to N exist. */
    SvResult (SV_CALL *length)(const SvLuaValues *values, uint32_t slot, uint32_t *out);
    /* A new table for a result. The table is a part of a result when "return_table" or a "set" or "append" call uses it. */
    SvResult (SV_CALL *new_table)(const SvLuaValues *values, uint32_t *out);
    SvResult (SV_CALL *set_boolean)(const SvLuaValues *values, uint32_t table, const char *name, int value);
    SvResult (SV_CALL *set_integer)(const SvLuaValues *values, uint32_t table, const char *name, int64_t value);
    SvResult (SV_CALL *set_number)(const SvLuaValues *values, uint32_t table, const char *name, double value);
    SvResult (SV_CALL *set_text)(const SvLuaValues *values, uint32_t table, const char *name, const char *text);
    /* A table inside a table. "out" is the slot of the new table. */
    SvResult (SV_CALL *set_table)(const SvLuaValues *values, uint32_t table, const char *name, uint32_t *out);
    SvResult (SV_CALL *append_boolean)(const SvLuaValues *values, uint32_t table, int value);
    SvResult (SV_CALL *append_integer)(const SvLuaValues *values, uint32_t table, int64_t value);
    SvResult (SV_CALL *append_number)(const SvLuaValues *values, uint32_t table, double value);
    SvResult (SV_CALL *append_text)(const SvLuaValues *values, uint32_t table, const char *text);
    SvResult (SV_CALL *append_table)(const SvLuaValues *values, uint32_t table, uint32_t *out);
    /* The results of the call, in order. At most SV_LUA_BRIDGE_RESULTS_MAX. A call that returns SV_OK without a result gives true. */
    SvResult (SV_CALL *return_nil)(const SvLuaValues *values);
    SvResult (SV_CALL *return_boolean)(const SvLuaValues *values, int value);
    SvResult (SV_CALL *return_integer)(const SvLuaValues *values, int64_t value);
    SvResult (SV_CALL *return_number)(const SvLuaValues *values, double value);
    SvResult (SV_CALL *return_text)(const SvLuaValues *values, const char *text);
    SvResult (SV_CALL *return_table)(const SvLuaValues *values, uint32_t table);
    /* The call ends with a Lua error that has this text (at most 200 bytes), for example for a bad argument. "call" should return
     * at once, and its result does not matter. */
    SvResult (SV_CALL *fail)(const SvLuaValues *values, const char *text);
};

/* The table of the API ID.lua. "names" has "count" names of at most SV_LUA_BRIDGE_NAME_MAX letters, digits and underscores, and it
 * stays valid while the plugin is active. "call" runs the function with that index. "caller" is the owner of the Lua plugin: give it
 * to the real function as its first argument. A result other than SV_OK makes the Lua call give nil, the name of the result and
 * the code. */
typedef struct {
    uint32_t size, version;
    uint32_t count;
    const char *const *names;
    SvResult (SV_CALL *call)(SvOwner caller, uint32_t index, const SvLuaValues *values);
} SvLuaBridge;
#pragma pack(pop)

#endif
