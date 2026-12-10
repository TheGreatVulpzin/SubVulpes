# Lua bridge for native libraries (design)

A native library offers a table of C functions to other plugins. A Lua plugin cannot call that table, because the names and the types of
the functions exist only in the header. This page describes how a library gives the server what it needs, so the server needs no change
for a new library.

Status: step 1 is built (the interface in `src/plugins/sv_lua_bridge.h`, the adapter in `src/plugins/runtime_lua_bridge.inc`, the test
`lua-services` with a hand written bridge in `tests/plugin_bridge_fixture.c`). The generator and the move of Patchouli and Ayalog are
not built. Today the server has a binding for Patchouli and Ayalog inside it (`src/plugins/lua_libraries`, see
[Lua plugins](sdk-lua.md)). The bridge replaces that code.

## The idea

The owner of the library runs a generator on the header of the library. The generator writes one C file. The owner compiles that file into
the DLL of the library. The file holds the code that reads Lua values, calls the real table and writes the results. The server only gives
a small interface for the values.

- The server never learns a library. It asks the library: "do you have a bridge?"
- The library has the compiler. The compiler builds the structs, so the offsets and the packing are right.
- A library without a bridge stays usable by C plugins. A Lua plugin gets `nil, "incompatible"`.

## How the server finds the bridge

A library with a bridge calls `SvPlugins.provide` with the name `ID.lua` (the ID of the plugin, a dot and `lua`) and version
`SV_LUA_BRIDGE_VERSION` (1). The host already allows a name with a suffix, so the host needs no change. A server that does not know the
bridge ignores the extra name.

When a Lua plugin calls `sv.plugins.find("sv.ayalog", 1)` or `borrow`, the adapter first gets the service as it does today. Then it asks the
same call for `sv.ayalog.lua`. If the bridge exists, the adapter builds the Lua table from the names that the bridge lists. If it does not,
the answer is `incompatible`.

## The table of the bridge

```c
typedef struct {
    uint32_t size, version;
    uint32_t count;                    /* The number of functions. */
    const char *const *names;          /* The names, in the order of the table of the library. Each name is the field name. */
    SvResult (SV_CALL *call)(SvOwner caller, uint32_t index, const SvLuaValues *values);
} SvLuaBridge;
```

`call` runs the function with that index. The first argument is the owner of the Lua plugin, as for every function of a service. The
bridge gives the owner to the real function. A result other than `SV_OK` makes the Lua call return `nil, "<name>", code`.

## The interface of the values

The server gives `SvLuaValues` to each call. A value is a number of a slot (`uint32_t`). The arguments are the slots 0 to `argc - 1`. A
slot is valid until the call returns. A text that a function gives out stays valid until the call returns too.

| Function | Effect |
| --- | --- |
| `argc` | The number of arguments. |
| `kind(slot)` | `NIL`, `BOOLEAN`, `INTEGER`, `NUMBER`, `TEXT` or `TABLE`. |
| `to_integer(slot, &i64)`, `to_number(slot, &double)`, `to_boolean(slot, &int)` | `SV_INVALID` when the kind does not fit or the value is out of range. A number that is not finite is `SV_INVALID`. |
| `to_text(slot, &ptr, &length)` | A text of at most 4096 bytes with no zero byte. |
| `field(slot, "name", &slot2)` | A field of a table. `SV_NOT_FOUND` when it is `nil`. |
| `element(slot, index, &slot2)`, `length(slot, &n)` | A list. At most 4096 elements. |
| `new_table(&slot)` | A table for a result. |
| `set_integer`, `set_number`, `set_boolean`, `set_text` `(table, "name", value)` | A field of a result table. |
| `set_slot(table, "name", slot)`, `append_slot(table, slot)` | A field or an element that is another table. |
| `return_nil`, `return_boolean`, `return_integer`, `return_number`, `return_text`, `return_slot` | One result of the call. At most 8. |
| `fail(text)` | A Lua error, for a bad argument. The text has at most 200 bytes. The call ends with a Lua error, not with `nil, name, code`. |

The server enforces the limits of a service call: 4 levels of tables, 1024 values, 65536 bytes for a text, and the work budget of the
caller. A function that the library calls takes work from the same budget.

The values are copied into the server, so a library never holds a Lua object.

## What the generator writes

`tools/sdk/gen_bridge.py HEADER` reads the header (`size, version`, then the function pointers with `SvOwner` first) and writes
`NAME_lua.c`. For each function it writes the code that:

1. reads each argument with the functions above, and stops with `fail` on a type that does not fit,
2. fills the record structs by field name, as `sv.ayalog.record{ action = "x", ... }`,
3. calls the function of the table with the owner of the caller,
4. writes the results.

The record rules are the same as for the API of the server: a field that is not in the Lua table keeps the value 0, and `size` is set
by the code. A `const char *` field must be a Lua text. The shapes that the generator does not know (a byte buffer, a buffer with a
capacity, a callback, `void *`) stop the generator with the name of the function. The author writes that function by hand.

The library calls one function in `enable`, after its own `provide`:

```c
SV_LUA_BRIDGE_PROVIDE(plugins, owner, "sv.ayalog", &ayalog_table);   /* the generated file defines the bridge */
```

## Order of work

1. The server: `SvLuaBridge` and `SvLuaValues` in a header of the SDK, the adapter that finds `ID.lua` and calls it. The existing
   functions of `lua_libraries` stay until step 3 is released.
2. `gen_bridge.py` in the SDK, with a test that builds a library from a header and calls it from Lua.
3. Patchouli and Ayalog in the Workshop get a bridge.
4. The server removes `src/plugins/lua_libraries` and the generated library code.

## Rules of the adapter

- The adapter looks for `ID.lua` first. A library without it uses the binding inside the server, if there is one, and otherwise gives
  `incompatible`.
- A value that goes to the library is copied into a pool of plain C values (4096 values, 128 KB of text). A table has at most 4
  levels and 1024 values, and a text at most 65536 bytes. A function, a thread and userdata are a Lua error.
- The results go back after "call" returns. A Lua error during the copy cannot leave the pool behind.
- A text of the pool never moves, so a pointer from `to_text` stays valid during the call.
- "fail" and a result other than `SV_OK` are different: "fail" is a Lua error for a bad argument, and a result gives `nil, name, code`.

## Open questions

- Whether a library may offer a function that gives back a text that it owns. Today the bridge asks for text in the call only.
- Whether the version of the bridge must rise with each new function of the value interface, or whether `size` of `SvLuaValues` is enough.
  The plan is `size`, as for every table of the SDK.
