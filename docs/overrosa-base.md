# OverRosa base

Plan to give SubVulpes Server (SVS) and the Workshop a base for the mods of OverRosa 0.1.
OverRosa is a client that loads content from the server. Its host library runs inside a server.
Status: step 1 (plan). Later steps update this page.

## The option

One option covers everything: **`overrosa_compat`** (`0` or `1`, default `0`).
The launcher shows it as "OverRosa compatibility".
It lives in `user/overrosa.ini`, next to `user/plugins/`. The server reads that file at start, and the launcher writes it.
There is no `subvulpes.ini` in SVS: `sv_main_loop_install` in `main_loop.c` is dead code that nothing calls.
`config.txt` stays the game file. The server takes no key for this from it.

| State | What happens |
| --- | --- |
| Off (default) | No host, no thread, no TCP socket, no packet filter, no new log line, no new launcher text. Same as today. |
| On | The server runs the OverRosa host (UDP filter on the game port, HTTP on the same TCP port). It reads the mod list, `host.ini` and the map mods. The launcher shows the mod list, the host policy and the map notice. |

The host also stays off when the option is on and the mod list is empty.
A build without the vendored code logs one line and ignores the option.

## Step 1: how SVS gets the host code

**Choice: a pinned copy in `src/overrosa/`, with an update script and a check.**
It is not `third_party/overrosa`: that folder is ignored by git and `check_repo.py` refuses it.
A fetch at build time (as for Speex) needs the network, so CI and a clean checkout would break.

- `src/overrosa/` holds the host files and the shared rule files, copied as they are from an OverRosa tag.
  Host: `host.c`, `host_catalog.c`, `host_offer.c`, `host_request.c`, `host_head.c`, `host_net.c` and the headers.
  Shared: `wire`, `offer`, `json_read`, `sha256`, `asset_slots`, `name_rules`, `mod_manifest`, `media_check`, `map_check`, and `asset_core.h`, `numeric.h`, `files.h`.
  The exact list comes from the include closure of the host. The update script computes it.
- `src/overrosa/PIN.txt` has the tag, the commit and the SHA-256 of each file.
- `tools/overrosa/update.ps1 -From <OverRosa checkout> -Tag vX.Y.Z` copies the files and writes the pin. It refuses a dirty checkout or a commit that is not the tag.
- `tools/ci/check_overrosa_pin.py` compares each file with the pin. `check_repo.py` calls it. A hand edit fails CI.
  So the file rules (`media_check.c`, `map_check.c`, `mod_manifest.c`) are never forked. A change goes to OverRosa first.
- First pin: `v0.1.0`. Newer commits of OverRosa are not a release.

**Name clash.** OverRosa `files.h` differs from the SVS one (it adds `sr_name_ok` and `checkfilespec`).
So the vendored files build as a CMake OBJECT library with their own include order, and the SVS game code never sees `src/overrosa/`.
Only the glue `src/server/overrosa_glue.c` includes `host.h`. It is compiled only when `SV_OVERROSA_COMPAT` is set, and it sets the define `SR_OVERROSA_HOST`.
The build option is on for release builds. The runtime option decides whether the host starts.

## What SVS core must add (small, inert when off)

1. A packet filter hook in `recvpacket` (`src/net/packet.c`). A NULL filter is today's code.
2. Calls to prepare the world, start and stop the host in `main_loop.c`, behind the option.
3. The asset layer for map mods (step 5). The rules are `asset_core.c`, vendored with the pin. SVS adds a small `src/game/assets.c` with the real disk (it matches `assets.c` of OverRosa, and SVS has the same `sr_data_filelist`).
   The loaders `block_mesh.c` (2 opens, 2 lists) and `buildings.c` (2 opens) call `asset_open` and `asset_list`. With no mod set, these return the game file: same result as today.
   The SVS loaders are less strict than the ones of OverRosa. This is safe, because the host runs `map_check.c` on each mod file before the server sets the mods.
   `asset_core.c` reads mods from `overrosa/mods/<id>/`, a fixed root. The pack source (step 3) stages checked mods there.

## Steps

| Step | Result | Commit |
| --- | --- | --- |
| 1 | This page. | plan |
| 2 | `kind=mod` valid in `plugin.ini`. Map to `mod.ini`. Tests: good mod, bad id, `..`, `scripts/`. | manifest |
| 3 | Pack source: `.svmod` or Workshop item to a checked folder, as a `HostFs`. Hostile archive rules. Tests. | pack source |
| 4 | Option, glue, mod list in config (id, required or optional, address), `host.ini` options. | wiring |
| 5 | Map mods before level load. `host_catalog_world_hash` in the key of the saved world. Mod list change while running: map stays, log asks for a restart. | map mods |
| 6 | Design for the holding game. Code only if small and safe. | holding |
| 7 | Launcher: switch, mod list tab, policy, map notice. Test on and off. | launcher |
| 8 | Workshop: kind `mod`, `tools/build_mod.ps1`, index fields, template. | workshop |
| 9 | Docs: `plugin-store.md`, Workshop README. | docs |

## Required mods

The owner decides what a player must have. Three levels, from the strongest:

1. **Always required.** A mod with a map file. The host forces it, and the owner cannot lower it.
2. **Required by the owner.** Each mod in the list has the mark `required` or `optional`. The owner can mark any mods, one or all.
3. **All required.** The key `require_all=1` makes every mod required. It overrides the marks `optional` of single mods.

A player without a required mod cannot join. A player without an optional mod joins with the default file.
The adapter writes the final mark into `required=` of the staged `mod.ini`. The launcher shows the final mark and why (map, owner, all).

## Mapping of the manifest (step 2, draft)

| SVS `plugin.ini` | OverRosa `mod.ini` |
| --- | --- |
| `id`, `name`, `version`, `author`, `license`, `icon` | the same keys |
| `kind=mod`, `side=client` | none (a mod is always client data) |
| `api` | `min_api` (OverRosa API number) |
| mod list mark `required` | `required=1` (the adapter writes it into the staged copy) |
| `library`, `live`, `capabilities`, `runtime`, `entry` | refused: a mod holds data only |

A mod has no code. The adapter refuses `scripts/`, executables and archives inside the mod.

## Clients without OverRosa (step 6, notes)

The host drops the join of a vanilla client on a map server. The player sees only "Connecting...".
`HOST_HOLD` lets the server send such a client to a game of its own. Design comes in step 6.

## Requests for OverRosa

For the owner to decide later. No change was made in OverRosa.

1. **The `required` mark and the address live in files of the mod** (`mod.ini`, `urls.txt`). The server owner wants to set them in the server config. Request: a field in the host API, or a mod list parameter, that overrides `required` and adds addresses. Until then the adapter stages a copy of the mod with those files rewritten.
2. **`host_net.c` is Windows only and holds the file system and sockets.** Request: the declaration of `sr_name_ok` in its own header, so a vendored copy need not take `files.h`.
3. **No archive reader.** Request: say if `overrosa_pack` will read a `.svmod`. SVS does it in step 3.
