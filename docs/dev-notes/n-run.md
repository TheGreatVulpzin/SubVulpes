# Bot run notes

Branch `feature/bot-run`, from `main` at `ca4ecb2`.
The bounds, errors and cleanup are in [bot controls](../game/bot-controls.md#walk-mode-and-walk-scale-n80). This page
records status and evidence.

## Needs status

| Need | Status | Notes |
| --- | --- | --- |
| N80 | Done | `SvGameAi.move_mode` and the property `human.walk_scale`. The hooks are in `sv_ai_after_player` (`plugin_ai.c`) and in `human_walk` (`humans.c`). |

## Tests

| Source | Cases |
| --- | --- |
| `tests/n_run/main.c` and `tests/n_run/plugin.c`, run by `tests/test_n_run.py` (CTest `n-run-api`, modes normal, reuse and reset) | Every error result of the method and the row, and a wrong thread. Mode 0 reaches the player and the human. `aim_mode` 1 keeps mode 2, and `aim_mode` 0 gives the chosen mode back. -1 and `release` give mode 1. `human_walk` runs 300 times with no level: a running body levels near 0.089 in each tick, and with scale 2 at twice that speed. The body of a real player refuses a write and walks at the speed of the game when a player takes a scaled body. A new human in the slot and a world reset start at 1. A disabled plugin gives mode 1 and scale 1 back while the world goes on. |
| `tests/plugin_game_fixture.c` | The property table has 46 rows. |
| `tests/abi_snapshot.txt` | `SvGameAi` has 27 methods and a size of 116. |

`human_walk` is no longer static, so that the test can run it: the test world has no level, so a body never stands.

## Removal proofs

Each check was taken out, the test was built again, and `n-run-api` failed.

| Check taken out | Failed at |
| --- | --- |
| The mode write after the AI | `tests/n_run/main.c` line 56 |
| Mode range (widened to 3) | `tests/n_run/plugin.c` line 41 |
| Mode 1 back on release and stop | `tests/n_run/main.c` line 132 |
| The scale of the target speed | `tests/n_run/main.c` line 86 |
| The scale of the limit | `tests/n_run/main.c` line 86 |
| The step divided by the scale | `tests/n_run/main.c` line 86 |
| No scale for the body of a real player (write) | `tests/n_run/plugin.c` line 60 |
| No scale for the body of a real player (walk) | `tests/n_run/main.c` line 127 |
| The human reference of the scale | `tests/n_run/main.c` line 109 (reuse mode) |
| The end of the scale when the plugin stops | `tests/n_run/main.c` line 133 |

## Limits

A playtest on the 0.24 client used a plugin bot that runs to a player with `move_mode` 0 and fights (walk scales 1
to 3). It worked as the plugin expects, and at scale 3, the bound, the bot did not trip. The playtest used a server
with this branch and #4 together. The legs and the view of other clients were not checked one by one.
