# SubVulpes development rules

SubVulpes is a modified server, based on OpenSubRosa24 at `svs-base` (`eb68519b0982583e188ceb619ff49f14f332e6d9`).
Read `docs/plano.md` before changes. S0 establishes the runnable Windows x86 base.
Core rule changes belong here. OverRosa is the future modified client.
Keep simulation, protocol handling and unconditional memory/representation checks in the core.
Plan new administration and configurable policies as official plugins, with required modules where needed.
Official plugins use the public API and separate versions/packages so compatible updates do not require a core rebuild.

## Scope and build

- Build the normal server and launcher with `tools\build_hook.bat`.
- The server uses direct C calls and separate typed objects in `src/server/storage.c`.
- Keep image allocation, address dispatch, lifted sources and verification adapters out of the server target.
- Run `python -I tools/ci/check_native.py` after storage or build changes.
  The native dependency check needs a normal build first.
- There is no gate, lifter, harness, hook DLL or recording target in this repository.
- Preserve S0 runtime behavior until a later milestone explicitly changes it.
- Use focused tests, local server runs and launcher Start/Stop checks for changes.
- Run `python -I tools/ci/check_repo.py` before each commit.
- Put field names in `analysis/structs/names.csv`. Do not assign a second name to an existing offset.
- The type headers are plain source. Edit `src/include/sr_types.h` directly. Keep the size and offset assertion of each field.
- `analysis/structs/layout_reference.h` is a record-size reference. It is not a runtime dependency.
- `src/server/storage.c` and `src/include/sr_storage.h` are plain source. Edit them directly. Preserve the defaults and shared storage aliases.

## Code and text

- Write code, comments, docs and commit messages in English. Discuss work with the user in Portuguese (BR).
- Use clear C and short functions. Keep changes within the requested milestone.
- Use short comments with active voice and simple words. Explain reasons and behavior, not development history.
- Keep float conversions and x87 settings until a deliberate behavior change has tests.
- Use `os_rand()` for game randomness. Do not replace it with CRT `rand()`.
- State behavior changes and compatibility limits in `docs/game/`.
- Use SubVulpes in text. Use `subvulpes_server.exe`, `subvulpes_launcher.exe` and `SubVulpes-server-<version>.zip`.
- The launcher title is `SubVulpes Server Launcher`. Its update endpoint uses the SubVulpes repository.
- Make small commits in English. Do not add AI coauthor lines. Do not push or create tags without a user request.

## Privacy and ownership

- Never commit the original game executable, accounts, passwords, tokens, `config.txt`, logs, dumps or recordings.
- Only the original game executable is a problem. Game assets and data may be committed when a package or a mod needs them.
- Keep test data and build outputs in ignored `build/` folders. Do not copy private settings into reports.
- Keep `original/` and `third_party/` out of this repository.
- Public initial values may remain as typed C initializers in `src/server/storage.c` and their checked metadata.
  Do not embed executable sections or game binaries.
- Download approved game data from the upstream data release. Use only the public default config template.
- Check logs and screenshots for private data before sharing them.
- The GPL covers project code. The game and its assets belong to Cryptic Sea.

## The three projects

Changes travel in one direction: OpenSubRosa24 (OSR) to OverRosa (OR) to SubVulpes (SVS). The plan and the tools are in the OR repository (`docs/modular.md` S11, `docs/base.md`, `docs/changes-for-hosts.md`).

- **OSR** is the base game code (`svs-base` is a commit of it). OR took the same base and keeps a merge base with it, so an update of the base is a normal merge there.
- **OR** is the modified client. Its host module (`src/host` and the shared files it needs) is the OverRosa API of this server. This repository keeps a copy in `src/overrosa/` with `PIN.txt` (the OR commit and a SHA-256 for each file). Update it only with `tools/overrosa/update.ps1`, from a clean OR checkout at the commit that you want. Never edit a file of the copy by hand. `tools/ci/check_overrosa_pin.py` checks it.
- Read `docs/changes-for-hosts.md` of OR before each update of the pin: it lists what the server must do. The changes of OR in the game server files come as patches from `tools/export_base_patches.py` of OR.
- The plugin API of this server (Lua) stays manual on purpose. A change in a limit of OR reaches the plugin API only by a decision of the owner.
- An OR session does not push or merge here. This repository has its own sessions and rules.
