# SDK quick start

A plugin adds commands, event handlers and game changes to the server. You write it in C or in Lua. Both kinds use the same API, the same
manifest, the same capability list and the same test runner.

## Choose a kind

| | Native (C) | Lua |
| --- | --- | --- |
| Needs a compiler | Yes. MSVC x86. | No. A text editor is enough. |
| Speed | Full. | About 50 ms of work for one call. |
| Limits | None for the code. The host checks each API call. | Memory, work, depth and time. Each call has a budget. |
| Approval | The owner of the server approves the exact DLL. | The manifest lists the capabilities. A reviewed package binds them. |
| Libraries for other plugins | Yes. | A Lua plugin can offer and use services. |

Use Lua for commands, rules and small tools. Use C for work that needs speed, for a library that other plugins call, and for code that
reads many entities every tick. A native plugin has full access to the process, so the server owner must trust it.

## A native plugin

1. Build the template of the SDK, test it with a scenario, pack it and install it. [The first steps](sdk-first-steps.md) show each command.
2. Read [the API guide](plugin-sdk.md), [the manifest rules](plugin-manifest.md) and [the game API](plugin-game-api.md).
3. Write scenarios for the test runner. See [the runner page](sdk-test-runner.md).

## A Lua plugin

A Lua plugin is a folder with `plugin.ini` and `main.lua`.

```ini
[plugin]
id=my.hello
version=0.1.0
library=main.lua
api=1
live=1
runtime=lua
capabilities=read
name=Hello
description=The command hello writes the player count to the log.
author=Your name
```

```lua
sv.command("hello", "local", function(actor, arguments)
  local status = sv.status()
  sv.log("Hello: " .. status.players .. " players.")
end)
```

Test it with a scenario. The runner needs no game client and no game data.

```text
expect log "[Plugins] my.hello"
spawn player Ana
console hello
expect log "Hello: 1 players."
expect no-failure
```

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\run_plugin_test.ps1 -Plugin my.hello -Scenario hello.svtest -ServerExe SERVERFOLDER\subvulpes_server.exe
```

Then pack the folder with `tools\pack.ps1`. It writes `my.hello-0.1.0-lua.svplugin`. Install and review the package in the launcher, as for
a native plugin. The page [Lua plugins](sdk-lua.md) lists the limits, the events and the API tables.

## One example in both kinds

`examples/health` has the commands `heal`, `kill` and `imortal` in C and in Lua. One scenario passes for both. Read the two
sources side by side to see how a native call maps to the Lua API.

## Where to go next

| You want | Read |
| --- | --- |
| The functions and records of the API | [Game API](plugin-game-api.md), [plugin API](plugin-sdk.md) |
| The keys of `plugin.ini` | [Manifest](plugin-manifest.md) |
| Plugins that call other plugins | [Plugin libraries](plugin-libraries.md) |
| A native library that Lua plugins can call | [The Lua bridge](sdk-lua-bridge.md) |
| To pack and publish | [Packaging](sdk-packaging.md), [Workshop](sdk-workshop.md) |
| How the owner approves a plugin | [Approval](sdk-approval.md) |
| WASM | Deferred. Start it only when an author asks for a sandboxed compiled language. |
