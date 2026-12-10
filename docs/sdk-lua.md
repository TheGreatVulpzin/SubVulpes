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

## Not done yet

- The game tables of a native plugin (read, write, props, storage, AI, economy, shop, mission, engine, console, plugin services): the
  generator of the bindings (WP7) writes them.
- The capability list of a Lua plugin is not a wall yet, because the script has no call that needs one.
- String patterns run in C, and the instruction limit does not stop them. A hostile pattern can hold the server. Do not run Lua
  plugins of unknown authors until this is closed.
- No `.svplugin` package of the runtime `lua` was tested.

`tests/lua/` holds a test plugin. Copy `tests/lua/lua.test` to `plugins/` of a server folder, list it in `plugins/plugins.ini`, and run
the commands `luaecho`, `luaboom`, `luastatus`, `luatimer`, `luaspin` and `luamem` from the console.
