# OverRosa base

Plan to give SubVulpes Server (SVS) and the Workshop a base for the mods of OverRosa 0.1.
OverRosa is a client that loads content from the server. Its host library runs inside a server.
Status on 2026-12-08: steps 1, 2, 3 and 5 are done, and the world hash is in the key of the saved world.
Step 4 is done for the core: the vendored host, the option, the glue, the packet filter, the policy, the mod list
marks and the consent motd, icon and detail lines work. Steps 6 to 9 are done. The owner tested a real OverRosa
client against the server and it worked. The owner also tested the original game client (2026-12-09).
The address override (request 1) is built in OverRosa (pull request 17, `HostModOverride`), and the glue uses it since
the pin of 2026-12-08 (OverRosa `39bc56e`). The files of a mod are never rewritten. The player list stays off by decision of the owner.
See the table "Steps".

## The option

One option covers everything: **`overrosa_compat`** (`0` or `1`, default `0`).
The launcher shows it as "OverRosa compatibility".
It lives in `user/overrosa.ini`, next to `user/plugins/`. The server reads that file at start, and the launcher writes it.
There is no `subvulpes.ini` in SVS: `sv_main_loop_install` in `main_loop.c` is dead code that nothing calls.
`config.txt` stays the game file. The server takes no key for this from it.

| State | What happens |
| --- | --- |
| Off (default) | No host, no thread, no TCP socket, no packet filter, no new log line, no new launcher text and no map mod: the folder `overrosa/mods` stays unread. Same as today. |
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
- First pin: the branch `modular-s1` at commit `6762b58` (the user chose the modular work over a tag).
  The update script pins a commit, not a moving branch.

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

| Step | Result | State |
| --- | --- | --- |
| 1 | This page. | Done |
| 2 | `kind=mod` valid in `plugin.ini`, with `min_api` and `requires`. `--mod-validate-folder`. 81 tests: good mod, bad id, `..`, `scripts/`, links, code files. | Done. |
| 3 | Pack source: `.svmod` or Workshop item to a checked folder, as a `HostFs`. Hostile archive rules. Tests. | Done for `.svmod`: the format ([svmod.md](svmod.md)), the reader with the hostile rules and the hashes, `--mod-unpack`, and a Python test. |
| 4 | Option, glue, mod list in config (id, required or optional, address), `host.ini` options, and the fields of the consent screen (see below). | Done for the core: the option, the vendored host, the glue, the packet filter, the policy, the mod list marks ([mods.ini](#the-mod-list)) and the consent motd, icon and detail lines. The address override (request 1) is done. The player list and the launcher are open. |
| 5 | Map mods before level load. `host_catalog_world_hash` in the key of the saved world. Mod list change while running: map stays, log asks for a restart. | Done for the core: `asset_mods_set` runs before `leveleditor_load`, and the block/city/building loaders read through `asset_open`/`asset_list`. A client that cannot load maps is refused. The key of the query reply mixes the world hash, so a map change gives a new world. |
| 6 | Design for the holding game. Code only if small and safe. | Done for vanilla clients: the join goes through, the glue removes the human link, sends a chat message every 0.7 s and drops the connection after 30 s. An OverRosa client without map support keeps the refusal. |
| 7 | Launcher: switch, mod list tab, policy, map notice. Test on and off. | Done: the switch "OverRosa Compatibility" (with the Restart required badge), "Allow Vanilla Clients" with the choice "If Not Allowed" (Refuse or Holding Game), the text fields and the **Map** choice in the Game section live in Server Settings, and the page Save writes `user/overrosa.ini` and `overrosa/host.ini`. The Map choice enables the chosen map mod and moves the other map mods to `overrosa/disabled`. With the mode on, the Plugins tab becomes Plugins & Mods and the table lists the mods of `overrosa/mods` with a Category column and a Required column (Map, Owner, All, Manifest or No). "Install Plugin/Mod…" (one button for both) unpacks a `.svmod`, and the switch of a mod moves its folder between `overrosa/mods` and `overrosa/disabled`. |
| 8 | Workshop: kind `mod`, `tools/build_mod.ps1`, index fields, template. | Done: the builder reads the `mods/` folders, checks `mod.ini` (id, name, version, min_api, license) and the data-only rule, packs `packages/<id>-<version>.svmod` with `tools/build_mod.ps1`, and writes `kind=mod`, `min_api`, `requires`, `map` and the package. `templates/mod/` starts a mod. |
| 9 | Docs: `plugin-store.md`, Workshop README. | Done: the index fields of a mod, the kinds, the layout, the mods section and the template. |

## The mod list

The owner sets the marks in `overrosa/mods.ini`, next to the mods folder. One `key=value` per line, `#`
and `;` are comments. The server gives the marks to the host as overrides (`HostModOverride`), and the host
applies them while it scans. The files of the mod stay as the author wrote them.

| Key | Use |
| --- | --- |
| `required=<id>` | Mark one mod required. |
| `optional=<id>` | Mark one mod optional. |
| `require_all=1` | Mark every mod required. It wins over `optional`. |

A mod that no line names keeps the `required=` of its `mod.ini`. The address override is per file: the
client tries the GitHub raw address of the file first (offload), then the server. The server builds
those addresses from the file list of the mod and gives them to the host as an override. There is no zip and the client
does not read `.svmod`.

A mod change (add, remove or edit) needs a restart, like a plugin. The files `motd.txt`, `icon.png` and
`host.ini` reload while the server runs, and so do the consent detail lines. A map mod keeps the host
off until the asset layer of step 5 loads it on the server.

## The key of the saved world

SVS keeps no world file. The game builds the level from the seed and from `data/city.sbc`, and the
server saves only the accounts (`user/server.srk`). The key in the header of that save is the identity
of the world for a client: `createclientaccount` makes the account ids of a player from the key, so a
client that sees another key makes another account.

With a map mod, the query reply sends a key that mixes the key of the save with
`host_catalog_world_hash`:

- The same map gives the same key on each start, so the players keep their accounts.
- Another map gives another key, so each client makes new account ids. The accounts of the old map
  stay in the file, unused. That is the new world that the plan asks for.
- Removing the map mods returns the key of the save, so the server returns to its own accounts.
- A mod with no map file (a texture or a sound) does not change the key.
- The save keeps its random key. Only the query reply changes, so the file and the rest of the
  server stay as they are.

The hook is `sr_world_key_hook` in `src/net/server.h`. The glue sets it when a mod brings a map file,
and a build without the host keeps it NULL. The list of the item mods with their versions is not in
the key yet; it comes with the item ids of the plugin API.

## The policy (host.ini)

`overrosa/host.ini`, next to the mods folder, sets what the server does with each client. The file
reloads while the server runs. A missing file means accept every client.

| Key | Values | Default |
| --- | --- | --- |
| `overrosa` | `accept`, `ignore` (no mods) or `refuse`: what a client with OverRosa gets. The launcher sets no value for it; it stays `accept` unless the owner edits the file. | `accept` |
| `vanilla` | `accept`: a client without OverRosa may join, when no mod changes the map. `refuse`: the server turns it away. | `accept` |
| `holding` | How a vanilla client is turned away: `1` the holding game, `0` a plain refusal. | `1` |
| `holding_text` | The chat text of the holding game, at most 256 characters. The game shows 63 characters in one line, so the glue wraps the text at a space. | Your client is incompatible with this server. Please download the OverRosa client at https://github.com/TheGreatVulpzin/OverRosa |
| `refusal` | The text of a refused client, at most 128 characters. | This server does not take this client. |
| `connections`, `connections_per_ip` | The limits of the HTTP service. | The defaults of the host. |

The launcher writes these keys in Server Settings, in the OverRosa section.

`overrosa=` is an advanced key. The launcher does not write it and keeps the value that the owner sets.
`accept` is the normal value: the host still refuses a client that cannot load a required mod or the map.
`ignore` lets an OverRosa client join without the mods (for debugging). `refuse` closes the server to every
OverRosa client.

## Required mods

The owner decides what a player must have. Three levels, from the strongest:

1. **Always required.** A mod with a map file. The host forces it, and the owner cannot lower it.
2. **Required by the owner.** Each mod in the list has the mark `required` or `optional`. The owner can mark any mods, one or all.
3. **All required.** The key `require_all=1` makes every mod required. It overrides the marks `optional` of single mods.

A player without a required mod cannot join. A player without an optional mod joins with the default file.
The adapter gives the final mark to the host as an override of `required`. The launcher shows the final mark and why (map, owner, all).

## Fields of the consent screen (step 4, proposed)

The host takes these fields from the server. Each one is checked by the host, and a bad value is left out with a log line. The defaults below are proposals. The owner has not confirmed them.

| Field | Source in SVS | Default |
| --- | --- | --- |
| Message of the day (up to 256 characters) | `overrosa/motd.txt`. The launcher has the box **MOTD Message** in Server Info (250 characters at most). | Empty |
| Server image (PNG, up to 256 KB) | `overrosa/icon.png`. The launcher has **Server Image** in Server Info, with a preview, **Choose…** and **Remove**. | None |
| Detail lines (server name) | Built from the game state | On |
| Names of the players | The player table, read at each offer | **Off.** The consent screen shows them to people who have not joined yet. |
| List of plugins | The active plugins (`hide_plugins`) | **Hidden.** It shows how the server is set up. |

## Bundles (a plugin and a mod in one item, future)

`kind=bundle` stays reserved. The design is a container with two manifests, not one manifest with both sets of keys.
The package has `bundle.ini` (id, version, the two parts), a folder `plugin/` with a plugin manifest and a folder `mod/` with a `kind=mod` manifest.
Each part goes through its own validator, so the rules for hostile files do not mix. The plugin part lists the mod part in `requires`, and the Workshop installs and updates both together.
With the option off, only the plugin part runs and the plugin gets `SV_UNAVAILABLE` from the content calls. Not built. It belongs to step 8 as a reserved field.

## Mapping of the manifest (step 2, draft)

| SVS `plugin.ini` | OverRosa `mod.ini` |
| --- | --- |
| `id`, `name`, `version`, `author`, `license`, `icon` | the same keys |
| `kind=mod`, `side=client` | none (a mod is always client data) |
| `api` | `min_api` (OverRosa API number) |
| mod list mark `required` | `required=1` (the adapter sets it as an override) |
| `requires=<mod id> <min version>[, ...]` | `requires` (same text; OverRosa ignores it today, request 6) |
| `library`, `live`, `capabilities`, `runtime`, `entry` | refused: a mod holds data only |

A mod has no code. The adapter refuses `scripts/`, executables and archives inside the mod.

## Step 6: holding game

A client that cannot play the map (vanilla, or no map support) sees a game and a message, not
"Connecting..." forever. The owner's idea: the server tricks the client into showing a map, sends a
chat message, and kicks the client after a few seconds.

The host drops the join of a `HOST_HOLD` decision, so the glue accepts the client and holds it in the
game (`overrosa_server_tick` in `src/server/overrosa_glue.c`, one call each tick):

1. A vanilla client is allowed when the owner allows vanilla clients and no mod changes the map. When
   it is not allowed, the server turns it away with the style of `holding`: the holding game, or a plain
   refusal. `holding=0` turns the holding game off. An OverRosa client without map support keeps the
   refusal, because the offer would name the map mod that it cannot load.
2. The client joins, so it receives the world from its own files. The glue removes the human link of
   the held player, so it does not move, hit anything or trade. The client sends normal input, which the
   game needs to start the state packets after the new game packet. A vanilla client may wait for a
   state packet before it sends input, so after the new game packet the glue moves the game id of the
   held connection to the round: the state packets then start.
3. The glue writes the holding text on the client about every 0.7 seconds, as chat lines of at most 63
   characters. The text repeats until the kick, so it stays in the chat. The default text points to the
   OverRosa repository: "Your client is incompatible with this server. Please download the OverRosa
   client at https://github.com/TheGreatVulpzin/OverRosa". The owner changes it with `holding_text` in
   `host.ini` or in the launcher. The glue does not move the event ack of the client: the client needs
   the events of the join to end its "Synchronizing..." screen.
4. After 30 seconds the glue drops the connection (the old `idle_ticks` path). It does not block the
   address, so the player can install OverRosa and join again.

Limits:
- The client's default map and the server's mod map differ. The objects sit at odd places.
- The held player stays in the player table for 30 seconds, with an account.
- A client that cannot load the map must not crash on the world. The original game client was not
  tested yet. A synthetic vanilla client (46-byte joins, zero inputs, real event acks) proved the
  policy hold, the join, the state packets, the message text and the kick.

## Done and open

| Done | Open |
| --- | --- |
| The plan, the option and the vendored host with its pin and CI check (steps 1 and 4). | The address override (request 1) and the player list (step 4). |
| `kind=mod`, `min_api`, `requires` and `--mod-validate-folder` (step 2). | The code of the plugin API for mod content. It waits for S2 and S3 of OverRosa. |
| The `.svmod` reader, `--mod-unpack` and its test (step 3). | A test with the original client and with a real OverRosa client. Nothing ran against them yet. |
| The glue, the mod list marks, the consent fields, the map loading and the world key (steps 4 and 5). | |
| The holding game for vanilla clients (step 6). | |
| The launcher with the switch in Server Settings, the mods in Plugins & Mods and the enable switch of a mod (step 7). | |
| The Workshop side: `kind=mod`, `tools/build_mod.ps1`, the index fields and the template (step 8). | |
| The docs of the mod kind and of the Workshop (step 9). | |

## Requests for OverRosa

For the owner to decide later. No change was made in OverRosa.

1. **The `required` mark and the address live in files of the mod** (`mod.ini`, `urls.txt`). The server owner wants to set them in the server config. Request: a field in the host API, or a mod list parameter, that overrides `required` and adds addresses. Done: `HostModOverride` (pull request 17), used by the glue.
2. **`host_net.c` is Windows only and holds the file system and sockets.** Request: the declaration of `sr_name_ok` in its own header, so a vendored copy need not take `files.h`.
3. **No archive reader.** Request: say if `overrosa_pack` will read a `.svmod`. SVS does it in step 3.
4. **A shared reader for item files** (`items/<name>.ini`) in `src/common`, so the SVS server reads the record with the code of the client. Also a call that gives the host the item numbers before the server builds its tables.
5. **The accepted optional mods in `HostClient`** (S7), and the state of each client (none, refused, partial, full) as a plain call, so the glue can feed the plugin API.
6. **`requires=<mod id> <min version>` in `mod.ini`**, read by `mod_manifest.c` and checked by the host when it makes the offer.
7. **Budgets in the catalog**: the numbers that each mod uses and the limits, readable by the server, so the launcher can show them.

## Plugin API for mod content (design only)

Nothing here is built. It follows the plan `docs/modular.md` of OverRosa (slices S1 to S7). Every call is a new table of the plugin API, named `SvOverRosa`, with its own capability `overrosa` and the danger level `high`.

**A plugin that depends on OverRosa (decided 2026-12-08).** A plugin may use these calls even when it ships no mod, for example to play a sound or to show a widget. That plugin makes the server depend on OverRosa. This is allowed, and the docs of the plugin must say it: the manifest names the capability `overrosa`, and the page of the plugin says that OverRosa is required. With `overrosa_compat` off, the calls do nothing and return `SV_UNAVAILABLE`, so the plugin does not crash. A vanilla client gets no effect from the calls.

**A bridge to remove the dependency (idea, 2026-12-08).** A bridge plugin, like ViaVersion in Minecraft, can translate each call for a client that has no OverRosa: a sound becomes a base sound, a widget becomes a chat line, a new item becomes its stand-in. A call with no vanilla equivalent is dropped. The plugin then names `overrosa=optional` and the server runs without OverRosa. The vanilla client sees a picture of the effect, not the effect. The design is in OverRosa `docs/modular.md` (section 7). It is not built.

**Widened limits in the existing calls (decided 2026-12-09).** The existing calls of the plugin API stay as they are, and they grow with OverRosa. When `overrosa_compat` is on, a call that has a fixed numeric limit today (for example the item type number of the item and shop calls) takes the larger limit of OverRosa. When it is off, the limit and the error are the same as today. A new table is for what is genuinely new (names of mod content, client state, sound and widget calls). A plugin that only needs bigger numbers uses the old calls and needs no new capability. This does not break the ABI: a table or a record only grows at its end, and a limit is not a field. Every limit and table size sits in one file of OverRosa (`limits.h`), so a test can change it. OverRosa builds and tests the larger tables first. SVS follows, with the list in OverRosa `docs/svs-followups.md`.

### 1. Names and calls

A plugin names mod content as `<mod id>:<name>`, for example `demo-gun:rifle`. The host turns the name into a number (the order of the offer, the same on the server and on each client), so the plugin never sees the number of a registry.

| Call | Does | A client without the mod |
| --- | --- | --- |
| `item_id(name)` | The item type number of a name, for the existing item and shop calls. | Not a call to it: the item exists only in the world of the server. See section 5. |
| `spawn_item(name, place)` | Makes an item in the world. | The server holds or refuses this client when the mod is required. When it is optional, the server gives a stand-in item (S7). |
| `spawn_vehicle(name, place)` | Makes a vehicle of a template (S4). | Same as above. |
| `shop_add(shop, name, price)` | Puts the item in a shop. | The shop shows the stand-in. |
| `play_sound(name, place)`, `play_sound_to(player, name)` | Plays a sound (S2). | Dropped. No packet. |
| `hud_show(player, widget, name, value)` | Shows a message, a bar or an icon from a fixed set (S2). | Dropped. |
| Later: `spawn_effect`, `set_model(entity, name)`, `shake_camera(player, power)` | Effects and looks. | Dropped. |

Every call goes through the host. The host drops a call for a client that does not have the mod, and it never sends a packet that uses a mod that the player refused. The call returns `SV_OK`, or `SV_NOT_FOUND` for a name that no mod gives, or `SV_DENIED` for a client that is dropped.

How the plugin learns what a client has: `HostClient` gets the list of accepted mod ids (S7, request 5). The plugin calls `client_has(player, mod_id)` and reads an event `SV_EVENT_OVERROSA_JOIN` with the state of the client: `none` (a vanilla client), `refused`, `partial` or `full`. A call that needs a mod checks this list by itself, so a plugin that does not check is still safe.

### 2. The option

Each call sits behind the option `overrosa_compat`. When it is off, the table `SvOverRosa` still exists (the ABI does not change), but every call does nothing and returns `SV_UNAVAILABLE`, a new result code. A plugin reads it with `get_status()`, which returns the state `off`, `on` or `unavailable` (a build without the host). The events do not fire. The plugin with a `SvOverRosa` dependency in its manifest still loads: it must handle the code. The launcher shows the plugin state "OverRosa compatibility is off" and offers the switch.

### 3. Dependencies

A mod may say `requires=<mod id> <minimum version>` in its manifest. A list is allowed, separated by commas. Step 2 adds the key `requires` to the mod manifest and maps it to the same key of `mod.ini`. OverRosa ignores it today, so the adapter also checks it (request 6).
The host offers a mod only when each requirement is in the offer, with at least the minimum version, and the requirement comes first in the order. The Workshop index has the field `requires` for each mod (step 8). When a requirement is missing, the Workshop card says "Needs <name> <version>" with a button for it, and the Install button of the mod waits. The launcher shows the same text next to the mod in the mod list, and the state "missing requirement".

### 4. Budgets

Each mod has start-value budgets that the shared rules of OverRosa check (request 7): vertices, particles per second, sounds per second and widgets. The host reads them from the catalog. The launcher shows, for each mod in the list, the numbers that the mod uses and the limit, with the sum for the server. A mod over a budget is a bad file: the host leaves it out and the state says which budget. The numbers are start values, to measure with real assets.

### 5. Acceptance demo: a gun that a player buys and fires

The mod `demo-gun` has `items/rifle.ini`, a model, a texture and a sound. What SVS needs:

1. **The shop call.** A plugin calls `shop_add(shop, "demo-gun:rifle", price)`. SVS has `SvGameShop`. The new call takes the item number from the registry and writes the same record of the shop. The price in the file of the mod is the default.
2. **The item id.** The first free number after the base items, in the order of the offer (27 are used, so ids 27 to 63). The host gives the number to the game before the server builds its item table, so the table is the same as on the client. The server reads the file `items/rifle.ini` with the same reader as the client (request 4). SVS must change nothing in the simulation: it reads the record from the table.
3. **The saved world.** An item id is saved in the world, and the id depends on the mods. So the key of the saved world has the world hash (step 5) and the list of the item mods with their versions. The hash part is done; the list of the item mods comes with the item ids. A change gives a new world, and the log asks for a restart. A world that has an item of a mod that is gone loads the item as nothing, and the log says so.
4. **A client without OverRosa.** The item changes the wire (a type number above the base range), so the host refuses or holds that client, as for a map mod. With the holding game (step 6) it sees the holding game. With an optional mod and a stand-in, it sees the base gun.
5. **The shop price and the budget.** The shop price comes from the plugin. The fire delay and the bullets come from the file, and the server and client both read them.

### 6. What SVS does not decide

The item layout over 64 items, the format of `items/<name>.ini` and the numbers of the budgets are OverRosa work. SVS only follows them.
