# Plugin manifest

The file `plugin.ini` describes a plugin. The server, the installer and the launcher read the same rules.
The server holds the rules. The installer and the script `validate_plugin.ps1` ask the server, so no tool copies them.

## Keys

All keys sit in the section `[plugin]`. A key is lower case. A key that appears twice makes the manifest invalid.

| Key | Required | Meaning |
| --- | --- | --- |
| `id` | yes | The identifier. It is the only name for paths, dependencies and conflicts. |
| `version` | yes | The version of the package, such as `0.1.0`. |
| `library` | yes | The file of the plugin. It must be in the same folder. |
| `api` | yes | The ABI number. It is `1`. |
| `live` | yes | `1` when the plugin can start and stop with the server running. `0` when it needs a restart. |
| `runtime` | no | `native` (the default), `lua` or `wasm`. Lower case only. Only `native` is supported. |
| `capabilities` | no | The tables that the plugin may open. See the list below. No key means no table. |
| `dependencies`, `conflicts`, `role`, `unsafe_events` | no | See [the SDK page](plugin-sdk.md) and [plugin libraries](plugin-libraries.md). |
| `name` | no | A display name of 1 to 48 printable ASCII characters, such as `Health Commands`. |
| `description` | no | A line of up to 160 characters. |
| `author` | no | Up to 48 characters. |
| `homepage` | no | A web address that starts with `https://` or `http://`, up to 96 characters. |
| `icon` | no | The file name of a PNG in the plugin folder, such as `icon.png`. A safe lower-case name that ends in `.png`. The file is square, from 64 to 512 pixels, and at most 128 KiB. The package carries it. The server checks it when it validates a folder or a package, and never when the plugin loads. |
| `license` | no | An SPDX identifier, such as `GPL-3.0-only`: 1 to 32 letters, digits, dots, plus signs and hyphens. |
| `kind` | no | `plugin` (the default) or `mod`. A mod is client data: see [Mods](#mods). The value `bundle` is reserved and is refused for now. |
| `side` | no | `server` (the default for a plugin). A mod uses `client`. The value `both` is reserved and is refused for now. |
| `server_min` | no | The lowest server version that the plugin needs, such as `0.1.1`. Digits and dots, up to 23 characters. A server that is older than this version does not start the plugin. The state shows "The plugin needs a newer server." A suffix such as `-rc.1` does not count, so `0.2.0-rc.1` meets `0.2.0`. A development build has no version and accepts any plugin. Release builds carry the version of the tag. `subvulpes_server.exe --version` prints it. |
| `tags` | no | Up to 5 tags separated by commas, with no spaces. A tag has 2 to 20 characters from `a-z`, `0-9` and the hyphen, and no tag repeats. The plugin catalog uses them to filter. |
| `channel` | no | `stable` (the default), `beta` or `experimental`. The launcher hides the last two unless the user turns on Include Beta Versions. |
| `min_api` | no | Mods only. The lowest OverRosa API that the mod needs, from 1 to 1000. The default is 1. A plugin that uses it is invalid. |
| `requires` | no | Mods only. The mods that this mod needs: up to 8 entries separated by commas. An entry is a mod ID and, after a space, the lowest version, such as `base.pack 1.2.0`. A plugin that uses it is invalid. |
| `entry` | no | Reserved for the main file of a script plugin. The server refuses it until script runtimes exist. |

The display keys and the store keys (`icon`, `license`, `kind`, `side`, `server_min`, `tags`, `channel`, `entry`) are for people and for the catalog. They do not change what the plugin can do. An old manifest without them stays valid.
The display keys are for people only. The launcher shows the name first and the identifier in small text.
Every action, such as enable, disable or approve, uses the identifier.

## Mods

A mod has `kind=mod` in the same file, `plugin.ini`, in the section `[plugin]`. It holds client data only: textures, sounds, models and map files.
The server never loads it. It gives the mod to OverRosa clients (see [OverRosa base](overrosa-base.md)).

A mod needs `id`, `version` and `name`. It may use `description`, `author`, `homepage`, `icon`, `license`, `tags`, `channel`, `side=client`, `min_api` and `requires`.
A mod cannot use `library`, `api`, `live`, `runtime`, `capabilities`, `role`, `dependencies`, `conflicts`, `unsafe_events`, `server_min` or `entry`, and it cannot declare a `[setting.KEY]` section. Each one is an error.

```text
subvulpes_server.exe --mod-validate-folder FOLDER
```

The command checks the manifest and the folder. It prints one line that starts with `MOD` (id, version, name, file count, bytes) and returns 0, or it prints one `INVALID` line for each problem and returns 1.
The folder must have no link, no folder `scripts`, no file of code or archive (`.exe`, `.dll`, `.lua`, `.zip` and the like), and only safe names.
If `files.txt` exists, each line is `SHA-256 size path`. The path is relative, uses `/`, and has no `..`, no drive and no empty part. Each listed file must exist with that size.
The command does not read the content of a file. The rules of OverRosa do that when the mod is staged.
`--plugin-validate-folder` refuses a mod, and `--mod-validate-folder` refuses a plugin.

## Capabilities

The list has names separated by commas, with no spaces. A name appears once. The names and the tables they open:

| Name | Number | Table |
| --- | --- | --- |
| `read` | 1 | `SvGameRead` |
| `write` | 2 | `SvGameWrite` |
| `ai` | 3 | `SvGameAi` |
| `economy` | 4 | `SvGameEconomy` |
| `mission` | 5 | `SvGameMission` |
| `settings` | 6 | `SvGameSettings` |
| `storage` | 7 | `SvGameStorage` |
| `engine` | 8 | `SvGameEngine` |
| `shop` | 9 | `SvGameShop` |
| `props` | 10 | `SvGameProps` |
| `config` | 11 | `SvConfig` |
| `plugins` | 12 | `SvPlugins` |
| `network` | None | Connection address permission at bit 12. Danger: high. Reads the IP addresses of players. |

The host checks the list when the plugin calls `get_api`. A table that the manifest did not declare gives `SV_DENIED`, and the output pointer stays empty.
A declared table opens as before.

**What the list does.** It tells the approval screen and the administrator what the plugin uses. For an honest plugin it also catches a mistake.
**What the list does not do for native code.** A native plugin runs inside the server process. It can reach memory without the API. The list is a warning for it, and not a wall.
For a script runtime (Lua or WASM) the list is a hard wall, because a script can only call what the host gives it.

## Check a plugin

```text
subvulpes_server.exe --plugin-validate-folder FOLDER
tools\plugins\validate_plugin.ps1 -Path PATH -ServerExe subvulpes_server.exe
```

The first command checks a folder with `plugin.ini` and the library. The script checks a folder, a `.svplugin` file or a `.zip` file. It unpacks a package into a temporary folder first, and it refuses an entry with an unsafe name.
A good plugin gives one line that starts with `MANIFEST` and exit code 0.
A bad plugin gives one line `INVALID`, a tab, the key and a fixed message, for every problem, and exit code 1. The message never repeats the value.

The installer `tools\plugins\install_plugin.ps1` runs the same check on its staging folder before it copies any file.
It carries native code only, so `runtime=lua` and `runtime=wasm` are refused. Only native plugins are supported.

## Inspect a plugin for approval

Run one of these commands in the server folder:

```text
subvulpes_server.exe --plugin-inspect sv.health
subvulpes_server.exe --plugin-inspect path\to\sv.health-0.1.0-native.svplugin
```

The command reads an installed ID, a `.svplugin` file or a ZIP.
It does not load plugin code or save approval.
A successful command returns 0 and prints tab-separated records in this order:

```text
MANIFEST ID VERSION LIBRARY RUNTIME CAPABILITIES NAME DESCRIPTION AUTHOR HOMEPAGE
INSPECT 1 ID PAYLOAD_SHA256 MANIFEST_SHA256
DANGER CAPABILITY LEVEL TEXT
PACKAGE ZIP_SHA256
```

The spaces above stand for tabs. Empty display fields stay empty.
The first record uses the existing manifest format.
The number `1` identifies the inspection format.
The hashes use 64 lower-case hexadecimal characters.
The final record has an empty hash for an installed ID.
Its ZIP hash covers the original package bytes for a package.

One `DANGER` record describes each declared capability.
The levels are `low`, `high` and `highest`.
Read, storage and configuration use `low`.
Write and the other mutation capabilities use `high`.
Native code always has a separate `highest` record.
The native warning states that code has full process access and can read private data or stop the server.
The `unsafe_events` flag always adds its own `high` record.

Package inspection needs Windows PowerShell and the shipped `install_plugin.ps1` beside the server executable.
The installer reuses its ZIP entry checks, size bounds and payload checks.
It stages the checked bytes and asks the server to read the manifest with the manifest reader.
The internal `--plugin-inspect-folder FOLDER` command serves this step.
The server also calls the existing folder validator before it prints review records.
Files stay locked against writes and replacement while the server hashes and reads them.
The installer removes its temporary folder after the review.

A failed command returns a nonzero exit code.
A caller must require exit code 0 and the full record set before it uses a review.
A partial report does not grant approval.
Only native packages are supported.

## Network capability and connection identifiers

`network` is capability bit 12, after `plugins`. It grants the real IPv4 address through the existing read table.
Danger level: high. Reads the IP addresses of players. No new table exists.
Without `network`, `ip` contains four zero bytes and `flags` bit 0 (`SV_CONNECTION_MASKED`) is set.
With `network`, the address is real and bit 0 is clear. Port, idle ticks and spectate remain available to read callers.
Both callers receive the same `address_id` and `network_id`. These are 32-bit HMAC-SHA256 hashes scoped to the profile.
The address hash uses all four IPv4 bytes. The network hash uses the first three bytes, with a separate domain byte.
The host makes a 16-byte salt with `BCryptGenRandom` once and saves it in `user/connection-salt.bin`.
The host reuses that file at each start. A missing salt creates new identifiers. A malformed file prevents startup.
Keep the salt private and preserve it to preserve the identifiers. The host never logs its contents or a real address.
The capability does not isolate native code. A native plugin can read server memory, including the salt.
