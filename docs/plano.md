# SubVulpes milestones

SubVulpes is the modified server. OverRosa is the future modified client.
The initial base comes from `svs-base`, commit `eb68519b0982583e188ceb619ff49f14f332e6d9`.
The direct-call and native-storage changes from OpenSubRosa24 commits `ed4aef5` and `6e56d22` are now imported.
See [synchronization evidence](upstream-sync.md) for local checks and remaining validation limits.

## S0: Runnable base

Build `subvulpes_server.exe` and `subvulpes_launcher.exe` on Windows x86.
Run the server in a separate test folder with public release data.
Check launcher Start and Stop, package names, update destination and repository privacy.
Record observed results and limits in `docs/s0.md`. S0 does not prove full gameplay equivalence.

## S1: Direct calls

**Complete for the structural migration.** The server calls C functions directly. The address dispatch table is removed.
Source review, build and startup/stop checks pass. The user accepts deferring the live client playtest.
That follow-up does not block S1 closure or establish full gameplay equivalence.

## S2: Global access

**Complete for the structural migration.** The server owns 138 separate typed objects, with no reconstructed image region.
Initial values, capacities, aliases and deterministic entity checks match the upstream migration tests.
The independent source review finds no actionable introduced defect. The native checks pass again at closure.
The type headers and `storage.c` are plain source: no generator and no game executable are needed.
The server calls the system direct (`src/platform/os_calls.c`): there is no import table and no `sr_import`.
The deferred client playtest remains a follow-up.
S3 runtime implementation is in progress. See [S3 evidence](s3.md).

## S3: Core boundaries and official native plugins

**In progress. S3 remains open.** The first native foundation and status fixture exist.
See [S3 evidence](s3.md), [plugin design](plugins.md) and [system coverage](plugin-api-map.md).
The coverage catalog defines intended reach. The current status proof does not establish that reach.

The server keeps game simulation, protocol handling and unconditional memory and representation checks in the core.
New administration tools and configurable server policies belong in official plugins shipped with the server.
Some official plugins are required and always active. Others are enabled by default or optional.
These activation classes are distinct. The first proof profile enables the status module but does not require it.
The production module catalog remains undefined. Define required modules before implementing those services.

The goal is to update an administration or policy plugin independently when the installed core API remains compatible.
Official plugins remain separate versioned modules rather than features compiled into the server executable.
An update that needs a new API capability can also require a core update.

Continue implementation in this order:

1. Complete the existing native framework, status proof and framework tests.
   Prove loader and manager states, versions, dependencies, content approval, command ownership, events and required-module failures.
   The status DLL and test fixtures prove the framework. They are not new production plugin work.
2. Complete the common API across every system in the [coverage catalog](plugin-api-map.md), with focused tests.
   Cover reads, mutations, decisions that plugins can replace or cancel, and resources owned by plugins.
   Add stable handles, relocation tracking, execution phases, lifecycle events, bounds and resource limits where each system needs them.
   Keep public ABI types independent of internal game record layouts.
   Record each mapped capability, its tested behavior and any unsupported operation or client limit before production plugin work starts.
3. Only after the API coverage proof, build production gameplay and administration plugins.
   Include administration commands, permissions, ban policy and persistence, RCON and optional log output.
   Then demonstrate two NPC behaviors, a custom mission, an effect with an existing weapon representation and an external snapshot consumer.
   First candidate for the mission and NPC examples (idea of the user): a boss bot that hunts the employees of a company.
   It needs the AI control, economy and mission operations N20 to N22 in [system coverage](plugin-api-map.md#planned-operations-for-ai-economy-and-missions).
   Optional stress example: a stylized video where items are pixels, headlines carry text and known sounds play.
   One object update sends at most 255 items and the item pool has 1,024 slots. The frame rate of the client is unknown.
   Core operations supply validated game access and lifecycle events. Plugins supply policy and features.
   The [legacy module catalog](legacy-modules.md) lists the commands and modules that the official plugins must reimplement.

Classify A7 through A10, B5, C3, C4, D11, D12 and persistent `ban_time` before their corresponding implementation.
Separate core invariants from plugin policy. Check compatible base fixes for OpenSubRosa24. See [placement notes](ideas.md).
Define A10, D11 and D12 first. Their inherited identifiers still have no description.

The current proof includes 58 native checks plus codec, handle, launcher and installation checks. See [S3 evidence](s3.md) for results and limits.
These checks do not close the full API coverage requirement or S3.

### Decision of 2026-11-09: Workshop source move

The official plugin source and tests now live in the Workshop. The behavior docs stay in this repository.
The server package embeds `sv.permissions`, `sv.patchouli`, `sv.ayalog` and `sv.admcmd`, all enabled by default.
`tools/release/embedded-plugins.txt` pins the Workshop source. The release builds it with the SDK of the current server.
`plugins/status` stays here as the core fixture and SDK example. The server package does not carry it.
The core tests no longer compile the source of another official plugin.
See [the completed move](plugin-store.md#the-source-of-the-official-plugins-moves-to-the-workshop-done-on-2026-11-09).

### State on 2026-12-09

The server `v0.4.1` (Kit) and the SDK `sdk-v0.4.1` are released (2026-12-03). The owner tested the original client with the server.
The test room results are not written in this repository yet.

OverRosa support is built (steps 1 to 9 of [OverRosa base](overrosa-base.md)). The server runs the OverRosa host behind `overrosa_compat`,
loads map mods before the level, holds a vanilla client in a short game when the owner asks, and takes the mod marks and GitHub addresses from the owner.
The vendored host is pinned to OverRosa `39bc56e`. The launcher has plugin folders, a mod list, one install button for a plugin and a mod,
and two Workshop filters (the seal and the kind).

Local `main` is ahead of `origin/main`. The owner pushes it when OverRosa is complete. The work is also on the branch `overrosa-base`.

Decision of the owner: the official plugins `sv.bans` (needs an in-game test), `sv.chatadd`, `sv.motd` and `sv.auditlogs` wait.
They stay open for later and do not block the OverRosa work.

What is still open:

1. **Lua (M3 and M4 of [the SDK plan](sdk-plan.md)).** M1 and M2 are done. No Lua code exists yet: WP6 (runtime adapter), WP7 (binding generator),
   WP8 (Lua adapter), then WP10 (parity examples and limit tests) and WP11 (documents). WASM (WP9) stays deferred. Lua is a 1.x addition (decision 13).
2. **Launcher progress.** The launcher does not show what is downloading. [The launcher audit](launcher-ux.md) records the gap:
   the operator cannot tell a wait from a stalled operation. Idea of the owner (2026-12-09): the item that downloads stays in the list, grayed out,
   with the status "Downloading". A very small progress bar sits under its name, as the save dialog of Word does, and it updates while the file comes.
   Plan the rest with the owner: the same view for updates and installs, and a cancel.
3. **Permissions window and server panel** (see "Future: permissions and server panel").
4. **Release candidate `v1.0.0-rc.1`.** Close the list of decision 13 first: the new manifest keys, the log format, the API items that change shapes,
   `sv.bans` with the `sv.admcmd` fixes, and the launcher with the store working.
5. **Close S3** with the four conditions of decision 5 of 2026-10-30.
6. **OverRosa next steps.** The wide item table and protocol 2 (OverRosa S1 and S2), then S3 (guns and items) and a new pin in this repository.
   The bridge for vanilla clients (S7) is an idea only.

### State on 2026-11-10

The server `v0.3.0` (Kit) and the SDK `sdk-v0.3.0` are released. The version order of decision 13 still holds for 1.0.
The Workshop builds the four embedded plugins, and the release package takes them from the pinned commit.
Plugins show a changelog, a capability list and a `breaking` note in the launcher. The Workshop index keeps older versions.
The Workshop test room (`sv.testroom` 0.3.0) has cases for the newer API: level reads, street map, account number,
health up to 1000, trigger ticks, body removal, bot policies, possession, `block_set`, and guided cases for `/arm` and `/car`.
None of them ran in the original client yet. The console and server control calls have no case, because the console does not nest inside `/test`.
The effect of `block_set` on the original client decides if plugins can change maps while the server runs.

### State on 2026-10-27

Step 1 (framework) is done for the planned cases. Commit `6d26ee8` adds checks for command permission, the command limit,
the stop event, metrics and subscriptions. `ctest --test-dir build/server` passes `plugin-lifecycle` with 58 native checks (57 at that commit, and one more with the `status` fix).

Step 2 (common API) is in progress.

- Reads: entity pages and eight snapshot methods (`92854b1`).
- Writes, version 1: twenty-four methods. They are `message`, `message_to`, `kick`, `add_money`, `teleport`, `set_looks`, `item_create`, `item_remove`, `item_equip`, `item_attach`, `item_detach`, `object_create`, `object_remove`, `npc_create`, `npc_remove`, `vehicle_exit`, `vehicle_enter`, `set_name`, `speak`, `bullet`, `bullet_hit`, `sound`, `headline` and `disown` (it gives up a thing that the host would end when the plugin stops). `teleport` moves a human, a vehicle or a free item.
- Property table (capability 10): `find`, `info`, `get`, `set` and `add` over named numbers with a range. It holds god mode, admin, team, health, bleeding, stun, spawn protection and the velocity of a bone and of an object.
  Decision of 2026-10-27: a new number of the game adds a row, not a method. A plugin area adds a group of rows with `sv_props_add_group`.
- Events (N16): the design is in [plugin events](plugin-events.md). Three kinds: notices in a queue, decisions at a safe point, and decisions inside the simulation. Built: the queue, the notices spawn, death and leave, the decisions at a safe point for chat and join, the damage scales, and the decisions inside the simulation (`unsafe_events`).
  Decision of 2026-10-27: the user allows kind 3, a decision inside the simulation, with the danger documented. The owner of the plugin takes the responsibility. The host keeps the write API closed inside it.
- Chat commands: a plugin owns a command name with the public, admin or local level (`d43e5af`).
- Private messages: the server writes an empty slot for each other connection (`0581091`).
- Plugin libraries and conflicts (N35 to N38): built and tested with real DLLs. The `SvPlugins` table (`SV_API_PLUGINS`, 12) lets a plugin offer an API to the plugins that depend on it (`provide`, `find`) and give a reason when it refuses to start (`refuse`). The manifest has `conflicts=`, `role=library` and a lowest package version in `dependencies=` (`sv.lib@1.2`). The host ends the items, vehicles and bots that a plugin made when it stops, and `disown` keeps one. See [plugin libraries](plugin-libraries.md).
- Plugin configuration set by the administrator (N23): built. The plugin declares settings in its manifest, the host checks every value, the administrator sets them in the launcher form or with `plugins config`, and the plugin reads them with the `SV_API_CONFIG` table. See [plugin settings](plugin-config.md).
- Planned and not started: library plugins (idea of the user, 2026-10-27). Today a plugin can declare dependencies, and the host then starts it only when they are active. A dependency does not give functions to the dependent.
  A library plugin offers its own table of functions with a name and a version. The dependents ask for it with `get_api`, as for the game tables. This needs four things:
  1. a call for a plugin to register its table,
  2. a version check between the library and the plugins that use it,
  3. a safe stop (the host stops the dependents before the library, and a stale table gives an error and no crash), and
  4. a copy of the table for each dependent that the host can invalidate.
  Examples: a phone and shop library that several plugins use, a permission and group library, a rank library. It follows the events and the plugin configuration (N23), because the configuration also has to know the dependencies.
  The first user is the C4 module, which finds its sales through the phones of the black market (see [the catalog](legacy-modules.md#changes-in-080)).
- Catalog 2026-10-27: version 0.8.0 of the legacy tool is merged into the [legacy module catalog](legacy-modules.md#changes-in-080).
  It adds the C4, crazy NPC pair and team rounds modules, and the needs N24 to N29 (damage decision, world flow writes, road graph, vehicle seat, object protection).
  Every need is a general operation. See the rule of generality in the catalog.
- Vehicle exit (`vehicle_exit`) and line queries (`line`, `aim`): N9 and N10 are done. That makes 10 of the 19 legacy operations, so the in-game test room is due.
- Not done: sounds, pushes on body parts, shop and settings operations,
  and the events of N11 to N19 in the [legacy module catalog](legacy-modules.md).

Step 3 (production plugins and examples) has not started.

### Decisions of 2026-10-27

1. **Sending by connection.** The server picks, for each connection, which bytes go into the packet. The format that the original client reads does not change.
   This allows private messages (done), private sounds, team chat and later a view that differs by player.
   A filter that changes the world the client believes needs its own design and a test with the real client, which stays deferred. See [system coverage](plugin-api-map.md#sending-to-some-clients-only).
2. **Legacy modules.** The commands and modules of the friend's script manager (version 0.7.1) become official plugins.
   The operations are N1 to N19 in [legacy-modules.md](legacy-modules.md). A newer version of the manager exists. Compare the catalog with it when the user provides it.
3. **Proof by removal.** Remove the check and show that the test fails. This is mandatory only for permission, memory bounds, overflow and privacy checks.
   For the fast build, run `vcvars32`, then `cmake --build build\server --target sv-game-test sv-game-read-fixture`, then `ctest --test-dir build/server -R game-api`.
   The scripts that apply the removals are not in the repository. Group several removals in one script and restore the source after each one.
4. **Client limits.** New models, sounds, types and maps do not block S3. Record each limit with the operation that it affects.
   Idea, not verified: reuse an existing weapon type with new rules. The client might show the name of the old weapon.
5. **Closing S3.** Do not close S3 because the written criteria are met. List each operation that has no support, with the reason, and ask the user to accept the list before the status changes to complete.
6. **In-game test room.** An optional test plugin, off by default, that guides the user in the original client.
   The user types a command. The plugin says what it tests, what the user should see, and which command comes next.
   Each new API operation adds one step. It is the first test with the real client, and it needs the user to play.
   The user decided on 2026-10-27 to build it at the halfway point of the API plan: when 10 of the 19 operations N1 to N19 are done.
   On that date 5 were done: N1, N2, N3, N4 (the five look selectors, not the colors) and N6. N7 followed in `83f34e0`, N5 in `c80db6b` and N8 (bots) in `9c31d54`, which makes 8. Not started.
7. **Second editor.** The user works without Codex for now. If another tool edits in a second worktree, two editors never touch one file.
   Each shared file (`CMakeLists.txt`, `sv_game_write.h`, `docs/s3.md`, `docs/continuation.md`) has one owner, and the user merges the branches.

### Decisions of 2026-10-30

1. **First release.** The first release is a release of the server. The SDK goes out as a pre-release on the GitHub releases page. Nobody pushes or tags without a request from the owner.
2. **Official plugins.** The official plugins must be built before the release: administration commands, permissions and ban policy. RCON and the jukebox are optional.
3. **A full API.** The API is made as full as possible. The road graph (R3), the removal of the body of a real player (R7), the block reads and edits (R8) and the trains (N49) come into scope, with the client limits written for each one.
4. **Lua.** Lua (M3 of [the SDK plan](sdk-plan.md)) comes after the first release.
5. **S3 closes** when four things hold: each operation of the catalog is done and tested or is on the list of operations with no support, and the owner accepts that list; the official plugins of the first release exist; the test room passes in the original client; and the SDK (M1 and M2) is merged and all test groups pass.
6. **Review before the release.** The owner checks the needs list and every user text (launcher, server and plugin messages, documents). The file for this check is `build/review/review-pack.md`.
7. **Launcher redesign (after the release).** The new launcher uses WPF with themes in resource dictionaries. WPF ships with .NET Framework 4, so the build stays a plain `csc` build with no SDK. The owner decides when it starts. The work starts from [the audit](launcher-ux.md) on the SDK branch. The sidebar attempt of 2026-10-30 is kept on the branch `codex/launcher-nav`.
8. **Web panel (after the release).** Reuse an existing game server panel (Pterodactyl, PufferPanel or Crafty) with a small template file, instead of a panel of our own. It needs the console lines and the console actor of need N54. The Pterodactyl daemon runs Linux containers and the server is a Windows program, so the panel choice needs a test first.
9. **Release layout (2026-11-01).** The server release `v0.1.0` and the SDK pre-release `sdk-v0.1.0` are two separate releases. The server zip carries the game data, as the CI makes it today. A separate data package (as OpenSubRosa24 does) comes later. `sv.permissions` and `sv.admcmd` start enabled in the server package.
10. **Jukebox in the server zip (after v0.1.0).** Add `sv.jukebox` to `plugins/official.ini`, as an optional plugin that starts disabled. Its CMake file must declare it with `OFFICIAL` and still build inside the SDK. The package tests and the `jukebox-sdk` group must pass. Ship no MIDI files from third parties. Replaced on 2026-11-03 by decision 12: the jukebox and the test room move to the Workshop.
11. **Author of local plugins (2026-11-03).** Every plugin that the owner makes in this repository names `Vulpzin` as its author in its `plugin.ini`. The launcher shows the author of the manifest and shows nothing when the manifest has none, so the official plugins must carry the name themselves. Change the manifests of the plugins in `plugins/` (status, permissions, admcmd, jukebox, testroom) and of the next ones (bans, motd, audit log). A change of a manifest changes the plugin hash, so do it in a release that already updates the plugins, and run the plugin tests and the package tests.
12. **Plugin store (2026-11-03).** The store is a repository `SubVulpes-Workshop` for plugins, mods and bundles (only plugins at first), split in `official/` and `community/`, with sources, a GitHub Action that builds the packages and hashes, and a branch `dist` with the catalog index. The launcher reads the index, caches it and its thumbnails, and installs a plugin of the catalog with one click, without a review window for official plugins. A file that the owner loads from outside keeps the full review. The manifest and the plugin system are renewed with the store. The plan, the layout and the index format are in [plugin-store.md](plugin-store.md).
13. **Version policy (2026-11-03).** The server and the SDK reach 1.0 without Lua, dynamic memory or 64 bits. Version 1.0 promises that ABI 1 (32-bit x86, `__cdecl`, packing 8) does not break. Lua, a script runtime and dynamic pools are additions and come in 1.x. A 64-bit server needs a new ABI (`api=2`), because pointers change size, so it is 2.0. A 64-bit build also uses SSE and not x87, and its results may differ from the original client, so it is research and it never blocks 1.0. Order: the 0.x releases (0.1.0, 0.2.0 and 0.3.0 are out), then `v1.0.0-rc.1`, then `v1.0.0` after a week without a break. Before the release candidate, close these: the new manifest keys (see [plugin-store.md](plugin-store.md)), the decision about the log format, the API items that change shapes (R11 is done as the `human.despawn` property, and N53 restart still gives `SV_STATE`), `sv.bans` and the `sv.admcmd` fixes, and the new launcher with the store working.
14. **Version names (2026-11-03).** Each major or minor version of SubVulpes (the server and the SDK) has a name. A fix (1.0.1) keeps the name of its minor version. The names are fox species in this order: all 0.x versions are Kit (a young fox), 1.0 Arctic, 1.1 Bengal, 1.2 Corsac, 1.3 Fennec, 1.4 Gray, 1.5 Island, 1.6 Pale, 1.7 Swift, 1.8 Tibetan, 2.0 Red. The name shows in the title of the GitHub release ("SubVulpes 1.0 Arctic"), in the release notes and in the launcher settings. It never shows in a tag, in a file name or in `version.txt`, which keep only the number. Only the release page of a new minor version (0.2, 0.3, and so on) shows a picture. A fix release (0.2.1) shows none. The Kit picture is Kit Bodega from the Gameoverse (`docs/images/kit-bodega.jpg`) with the caption "Kit Bodega. Author unknown. Edit by Vulpzin." The README does not show it. OverRosa gets its own naming theme, a funnier one. The owner chooses it with the friends who work on OverRosa.

Package and version production plugins separately. Check API and module dependencies before installation or activation.
Prove that a compatible plugin update needs no core rebuild and preserves private settings and plugin data.
A clean server restart is acceptable for installation. Live module replacement is not required for S3.
Check the normal build, controlled shutdown, launcher Start/Stop and runtime compatibility. Record focused tests and observed gameplay limits in the milestone evidence.
Required plugins use the common API and lifecycle. Missing required modules must prevent normal startup.

Loading a required RCON plugin does not enable a public listener by itself. Module activation and endpoint configuration are separate decisions.
Define authentication and request limits before exposing remote administration.
Define the exact command list, permissions, ban expiration rules and log outputs before implementing each official plugin.
The native foundation does not close the game API or official service work.
The complete mapped API remains future work. Production plugins and the gameplay examples follow its coverage proof.
Keep these examples within the original client limits stated in the system coverage catalog.
The SDK and Lua are done on the branch `lua-runtime`. WASM stays deferred.

## S4: Lua, WASM and external SDK

After the common API proof in S3, add Lua, then WASM hosts and an SDK.
Both hosts use the tested common API.
Status on 2026-12-10: the SDK, the test runner, the easy approval and the Lua host are built and tested (see [the SDK quick start](sdk.md)). The release waits for OverRosa. The WASM host is deferred until an author asks for it.
The owner pulled the SDK work forward on 2026-10-28: packaging, a test runner, easy approval and the Lua and WASM bridge. See [the SDK plan](sdk-plan.md).
Keep one public C API as the contract for official and third-party modules.
Document compatibility, examples and author tools against that tested contract.
Optional modes, integrations and other custom features use the same extension system.
See [plugin design](plugins.md).

## Future: permissions and server panel (owner plan, 2026-11-11)

The owner finds the permission commands hard to use. The plan moves the work to text files and a launcher window. It starts after the API work.

1. **Auto reload.** `sv.permissions` checks the date of `user/plugins/sv.permissions.groups.ini` every few seconds. A changed and valid file replaces the groups. An invalid file changes nothing and writes the error to the log. The plugin also writes the file again after each `/group` command, so the file always shows the real state. An edit from outside wins. This needs no channel from the launcher to the server.
2. **Permissions window in the launcher.** A WinForms window with the groups, the levels, the parents, the prefixes and the nodes. It saves the file with a temporary file and a rename. It uses no server and no port.
3. **Members.** Who is in which group moves to a text file in the same way, so the window can change it.
4. **Server panel (`sv.panel`).** An official plugin with a file bridge and no network.
   - The plugin writes state files each second or two: the players online, all accounts with money and play time, the groups and the bans.
   - The launcher drops one request file for each action in a spool folder. The plugin runs the command with `SvConsole.execute` and writes the reply.
   - Only a short list of commands is allowed (`ban`, `unban`, `kick`, `perm set`, `give`). The console runs as an administrator with no player, so this list is the only guard. It needs removal proofs.
   - The launcher window has four tabs: Players (kick, ban, give money), Accounts (also offline), Bans (unban, reason) and Roles (groups and members, like the roles of Discord).
5. **Limits.** It works on the machine of the server only. A web panel or a remote console needs the bridge from a worker thread to the server thread and an authentication design first. None of this ran in the original client.

Estimate: step 1 one hour, step 2 half a day, step 4 one day for the plugin and one to two days for the window.

## Cleanup subplan

Small style cleanups of inherited code are tracked in [cleanup](cleanup.md). They do not block a milestone.

## Later

Add dynamic pools, 64-bit builds, other platforms, an independent server list and server anti-cheat.
Check protocol limits before increasing pools. Client-dependent features belong to OverRosa.
