# Lua plugins

A Lua plugin is a plugin with `runtime=lua` and `library=main.lua` in its `plugin.ini`. The server runs it in its own Lua 5.4 state.
The code is in `src/plugins/runtime_lua.c`. The Lua sources are not in the repository: `python -I tools/sdk/fetch_runtimes.py --only lua`
fetches them into `build/runtimes` with a fixed SHA-256, and the build uses them when they are there. Without them the server builds
and a Lua plugin shows "This server has no Lua runtime."

## Limits

| Limit | Value |
|---|---|
| Memory of one plugin | 8 MiB. A script that wants more gets the Lua error "not enough memory". |
| Work of one call | 200 000 instructions for a command, an event or a timer, about 50 ms of wall clock. The error is "work limit". |
| Work of a damage decision | 5000 instructions, about 1 ms. |
| Work of the first run of the script | 5 000 000 instructions, about 1.2 s. |
| Commands of one plugin | 16 |
| Timers of one plugin | 32 |
| Errors | 10 in one minute stop the plugin. |

An error stops that call only. The log shows it as `[plugin.id] main.lua:18: message`.

The work of a call is counted in four ways, so that no script can hold the server:

- The instruction hook counts the Lua instructions.
- The pattern matcher of the string library spends from the same budget (`find`, `match`, `gmatch`, `gsub`). A pattern with a lot of
  backtracking stops with "pattern too complex". `tools/sdk/fetch_runtimes.py` makes this change in `lstrlib.c` after it fetches Lua,
  and it checks the hash of the changed file.
- A big allocation is work too (1 unit for each 128 bytes), so `string.rep` in a loop runs out of budget. A call that has no work left
  gets no more memory.
- A clock check at each hook stops the slow things that the instruction count cannot see, such as the comparison of two long strings.

`pcall`, `xpcall` and `coroutine.resume` raise the error again when the call has no work left. Without this, `while true do pcall(f) end`
would never stop. The same rule covers a coroutine that loops for ever.

## What the script can use

The libraries base, coroutine, table, string, math and utf8. These are removed: `io`, `os`, `package`, `debug`, `require`, `dofile`,
`loadfile`, `print`, `string.dump`, `math.random` and `math.randomseed`. `load` takes text only. `collectgarbage` only gives the memory in use.

| Function | Use |
|---|---|
| `sv.log(text)` | A line in the log, with the plugin ID. |
| `sv.tell(actor, text)` | A short text to a player. |
| `sv.random()` or `sv.random(n)` | The random stream of the plugin: a number from 0 to 1, or an integer from 1 to n. |
| `sv.status()` | A table with `tick`, `players`, `bots` and `uptime_ms`. |
| `sv.command(name, "public"/"admin"/"local", fn)` | `fn(actor, arguments)`. A text that it returns goes to the player. |
| `sv.on(event, fn)` | `fn(ev)`. For `chat` and `join`, a `false` result drops the event. For `chat`, a text result replaces the text. |
| `sv.after(ticks, fn)` and `sv.every(ticks, fn)` | `fn(id)`. A `false` result stops an `every` timer. |

The events are `tick`, `stop`, `lost`, `spawn`, `death`, `leave`, `chat`, `join`, `phone_digit`, `phone_call`, `damage`, `config`,
`round`, `vehicle`, `shot`, `object_gone`, `item`, `setting`, `account_save`, `core_command`, `admin_login` and `admin_success`.
The table `ev` has `kind` and `tick`, and then the fields of the record of the event. A game event has `player`, `human`, `actor`,
`account`, `item`, `object`, `value` and `extra` (references are 64 bit integers), and `lost` for the event `lost`. The other events:

| Event | Fields | The answer of the handler |
|---|---|---|
| `chat` | `player`, `text` | `false` drops the text. A string replaces it. |
| `join` | the game fields | `false` drops the player. |
| `phone_digit`, `phone_call` | `phone`, `number`, `human` | `false` denies. |
| `damage` | `attacker`, `human`, `object`, `source`, `amount` | `false` cancels. A number from 0 to 100000 is the new amount. It needs `unsafe_events=1`, and it is read only. |
| `config` | `key`, `old_value`, `new_value` | none |
| `setting` | `name`, `plugin`, `type`, `before`, `after` | none |
| `account_save` | `account`, `reason` | none |
| `core_command` | `player`, `name`, `arguments`, `builtin` | `true` allows, `false` denies, nothing keeps the default. |
| `admin_login` | `player` | `false` denies the login. |
| `admin_success` | `player` | none |

## The game API

A script reaches the same API tables as a native plugin, as `sv.<table>.<function>`. The tables are `read`, `write`, `storage`, `props`,
`ai`, `economy`, `shop`, `mission`, `engine`, `settings`, `config`, `server_control`, `console` and `plugins`. A table opens at the first
call, and only when the `capabilities` line of the manifest has it. Without it the call is a Lua error: `this plugin has no access to
sv.write (denied)`. The host decides this, as it does for a native plugin.

How the values map:

- A reference (player, human, item, object, account) is a Lua integer. Do not do math on it. It can show as a negative number.
- A vector is a table `{x=, y=, z=}`.
- A state record is a table with the field names of the C header (`sv.read.player(ref)` gives the fields of `SvPlayerState`). A fixed
  array is a Lua list. A text field is a string. The `size` and `reserved` fields are not shown.
- The output values of a function are its Lua results. A function with no output gives `true`.
- A failure gives `nil`, the name of the result and its number: `nil, "not_found", 6`. The names are `invalid`, `state`, `limit`,
  `conflict`, `denied`, `not_found`, `incompatible`, `io`, `dependency`, `restart` and `failed`.
- A wrong Lua value (a string for a number, a number that is not finite, a value out of range) is a Lua error.
- The constants of the headers are in `sv.const`, with no `SV_` prefix: `sv.const.ENTITY_PLAYER`, `sv.const.DENIED`.

Some functions have a form that suits Lua better:

| Function | Form |
|---|---|
| `read.entities(kind [, cursor])` | The list of references and the next cursor. |
| `read.within(kind, center, radius [, capacity])` | The references, the distances and `true` when more records matched. |
| `read.headline(index)` | The text. |
| `props.get(id, ref, slot)`, `props.set`, `props.add` | The value has the type of the property: integer, number or vector. |
| `engine.get(name [, type])`, `engine.set(name, value [, type])` | A number, an integer or a boolean by the type of the parameter. |
| `storage.get(scope, name [, subject])`, `put(scope, name, value [, subject])`, `erase` | Scope is `"session"`, `"account"`, `"server"` or `"entity"`. The value is a string of at most 1024 bytes. |
| `config.get_text(key)`, `console.execute(line)` | The text. `execute` also gives `true` when the reply was cut. |
| `ai.street_list(position, radius [, filter [, capacity]])` | A list of street positions. |
| `write.voice_play(source, file, flags, range [, listener])` | `file` is a string with the bytes of a WAV file. |

## Services between plugins

The functions are `sv.plugins.provide(name, version, functions)`, `sv.plugins.find(name, version)` and
`sv.plugins.borrow(name, version)`. They need the capability `plugins`. The host keeps its rules: the name is the ID of the plugin
or the ID, a dot and a suffix, the version must be equal, a plugin that uses `find` lists the provider in `dependencies`, and the
provider starts first and stops last. See [plugin libraries](plugin-libraries.md).

```lua
-- A provider (a library plugin works too). Call provide in the main chunk.
sv.plugins.provide("my.lib", 1, { add = function(a, b) return a + b end })

-- A user, with dependencies=my.lib in plugin.ini.
local lib = sv.plugins.find("my.lib", 1)
local sum = lib.add(1, 2)
```

`find` and `borrow` give a table of functions, or `nil, "<result name>", code`. A `borrow` handle works only in the callback that
borrowed it, as the host says for every borrowed service. A `find` handle works while the caller is active.

- **Values.** Arguments and results are copied between the two plugins, so they never share a table. A value is `nil`, a boolean, a
  number, a string (65536 bytes at most) or a table of these with text or number keys. A table has at most 4 levels and 1024 values.
  A function, a thread and userdata cannot go to the other plugin. A table with a cycle stops at the level limit.
- **Owner.** A function of a service runs with the owner of its caller, as for a native service. The host calls that it makes
  (`sv.log`, the API tables) use the owner and the capabilities of the caller. It cannot register commands, events or timers.
- **Work.** The function runs in the work budget of the caller. A loop in a service stops the call of the caller with `work limit`.
- **Errors.** An error in the function is raised again in the caller as a normal Lua error that `pcall` can catch.
- **Busy provider.** A plugin that runs a call cannot be called again by a service (A calls B, and B calls A). The handle is refused
  with `state`.

### Native libraries

A Lua plugin can use the service of a native library when this server has a binding for it. The bindings are generated from the
headers of the libraries, which are copies in `src/plugins/lua_libraries`: Patchouli (`sv.patchouli`) and Ayalog (`sv.ayalog`).

```lua
local log = sv.plugins.borrow("sv.ayalog", 1)
if log then
  log.record({ action = "give", actor = player, target = other, result = 0 })
end
```

The functions have the names of the C table. A record is a Lua table with the names of the fields, and a text field must be a string.
The host owner is the Lua plugin, so the library reads the names with the capabilities of the plugin. A native service that has no
binding gives `nil, "incompatible"`. `tools/sdk/check_bindings.py` compares each copy with the header in the Workshop.

A library can also carry its own bridge. The author runs `tools/sdk/gen_bridge.py` on the header in the build of the library, and the
library offers the API `ID.lua`. The server then needs no binding for that library, and no new server for a new library. The server
looks for the bridge first. See [the Lua bridge](sdk-lua-bridge.md).

## How the bindings are made

`tools/sdk/gen_bindings.py` reads the API headers and writes `src/plugins/runtime_lua_api.inc`. A function that it cannot write goes in
`tools/sdk/lua_manual.txt` and has code in `src/plugins/runtime_lua_manual.inc`. A function that a script does not get goes in
`tools/sdk/lua_skip.txt`. The generator also writes one table of functions for each native library (`lua_libraries`). `python -I tools/sdk/check_bindings.py` fails when a function of the API is in none of these, when a manual
function has no code, or when the generated file is old. Run it after each change of an API header.

## Package and approval

`tools/sdk/pack.ps1` makes `<id>-<version>-lua.svplugin` from a folder with `plugin.ini` and `main.lua`. `tools/plugins/install_plugin.ps1`
installs it, and `--plugin-inspect` shows its hash and capabilities. A Lua plugin has no native code, so the native approval of a DLL
does not apply to it. The `capabilities` line of the manifest is the limit of what the script reaches. A saved review (the trust
record) still binds it: if the script changes after a review, the plugin needs a new review.

## Not done yet

- A native library of a third party has no Lua binding until its header is added to `LIBRARY_HEADERS` in `tools/sdk/gen_bindings.py`.
- The answers of the event handlers (a denied join, a changed chat text, a new damage amount, a command decision) have no test with
  real players. The test plugin only registers the handlers.

`tests/lua/` holds a test plugin. Copy `tests/lua/lua.test` to `plugins/` of a server folder, list it in `plugins/plugins.ini`, and run
the commands `luaecho`, `luaboom`, `luastatus`, `luatimer`, `luaspin`, `luamem` and `luaapi` from the console.
The test `lua-limits` (`tests/test_lua_limits.py`) runs an endless loop, a memory bomb, a pattern with backtracking, a call without capability, the ways out of the sandbox and a plugin with an error in every callback. Each call ends in under one second, and the host keeps its tick.
`examples/event-test` is a plugin for a test with real players. An administrator arms a decision with `evtest` (deny the next join, replace or drop a chat text, change or cancel damage, deny phone calls, a game command or an admin login), and the log shows what each handler did. `events.svtest` runs the chat part with the test runner.
`examples/health` holds the commands `heal`, `kill` and `imortal` in C and in Lua. One scenario (`health.svtest`) passes for both, and the test `health-parity` runs it with the test runner.
A script finds a property id with `sv.props.find` in a command or an event, not in the main chunk: the game is not ready then.
The test `lua-services` (`tests/test_lua_services.py`) runs `svc.lib`, `svc.user` and `lua.aya` with a native fixture that has the table of Ayalog.
