# Lua plugins

A Lua plugin is a plugin with `runtime=lua` and `library=main.lua` in its `plugin.ini`. The server runs it in its own Lua 5.4 state.
The code is in `src/plugins/runtime_lua.c`. The Lua sources are not in the repository: `python -I tools/sdk/fetch_runtimes.py --only lua`
fetches them into `build/runtimes` with a fixed SHA-256, and the build uses them when they are there. Without them the server builds
and a Lua plugin shows "This server has no Lua runtime."

## Limits

| Limit | Value |
|---|---|
| Memory of one plugin | 8 MiB. A script that wants more gets the Lua error "not enough memory". |
| Instructions of one call | 200 000 for a command, an event or a timer. The error is "instruction limit". |
| Instructions of the first run of the script | 5 000 000. |
| Commands of one plugin | 16 |
| Timers of one plugin | 32 |
| Errors | 10 in one minute stop the plugin. |

An error stops that call only. The log shows it as `[plugin.id] main.lua:18: message`.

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

The events are `tick`, `stop`, `spawn`, `death`, `leave`, `chat`, `join`, `round`, `vehicle`, `shot`, `object_gone` and `item`.
The table `ev` has `kind` and `tick`. A game event adds `player`, `human`, `actor`, `account`, `item`, `object`, `value` and `extra`
(references are 64 bit integers). A chat event adds `player` and `text`.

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

`plugins.provide`, `plugins.find` and `plugins.borrow` are not offered: a script cannot give or use a table of C functions.

## How the bindings are made

`tools/sdk/gen_bindings.py` reads the API headers and writes `src/plugins/runtime_lua_api.inc`. A function that it cannot write goes in
`tools/sdk/lua_manual.txt` and has code in `src/plugins/runtime_lua_manual.inc`. A function that a script does not get goes in
`tools/sdk/lua_skip.txt`. `python -I tools/sdk/check_bindings.py` fails when a function of the API is in none of these, when a manual
function has no code, or when the generated file is old. Run it after each change of an API header.

## Not done yet

- The events `lost`, `account_save`, `core_command`, `admin_login`, `admin_success`, `damage` and `config` have no name for `sv.on` yet.
- A Lua plugin cannot offer a service to other plugins.
- String patterns run in C, and the instruction limit does not stop them. A hostile pattern can hold the server. Do not run Lua
  plugins of unknown authors until this is closed.
- No `.svplugin` package of the runtime `lua` was tested.

`tests/lua/` holds a test plugin. Copy `tests/lua/lua.test` to `plugins/` of a server folder, list it in `plugins/plugins.ini`, and run
the commands `luaecho`, `luaboom`, `luastatus`, `luatimer`, `luaspin`, `luamem` and `luaapi` from the console.
