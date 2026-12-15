# Bot teammate mask notes

Branch `feature/bot-friend`, from `main` at `ec4ce49`.
The bounds, errors and cleanup are in [bot controls](../game/bot-controls.md#teammate-mask-n83). This page
records status and evidence.

## Needs status

| Need | Status | Notes |
| --- | --- | --- |
| N83 | Done | The property `human.ai_friend`. The hooks are in `ai_assessthreats` and `ai_friend_in_line` (`player_ai.c`). |

## Tests

| Source | Cases |
| --- | --- |
| `tests/n_friend/main.c` and `tests/n_friend/plugin.c`, run by `tests/test_n_friend.py` (CTest `n-friend-api`, modes normal, reuse and reset) | Every error result of the row, and a wrong thread. With no mask two bots of other teams take the walker as a threat and do not hold fire. The bit of one team drops the threat of that team at once and makes it hold fire, while the bot of the other team still takes the threat. A plugin target still wins. 255 covers both bots, and 0 gives the threats back. A new human in the slot and a world reset start at 0. A disabled plugin gives the threats back while the world goes on. |
| `tests/plugin_game_fixture.c` | The property table has 51 rows. |

`friend_in_line` is no longer static (now `ai_friend_in_line` in `logic.h`), so that the test can run it.

## Removal proofs

Each check was taken out, the test was built again, and `n-friend-api` failed.

| Check taken out | Failed at |
| --- | --- |
| The drop of a threat on a friend | `tests/n_friend/main.c` line 83 |
| The friend in the line of fire | `tests/n_friend/main.c` line 84 |
| The end of the mask when the plugin stops | `tests/n_friend/main.c` line 124 |
| The human reference of the mask | `tests/n_friend/main.c` line 108 (reuse mode) |
| Mask range (widened to 256) | `tests/n_friend/plugin.c` line 40 |

## Real server probe

A probe plugin (not in the repository) made six armed plugin bots next to 24 bots of team 7 that had mask 255, and
read the threats of the guards every 30 ticks for about 100 seconds. With the mask: 0 threats on team 7 and 0 shots.
With mask 0: 597 threats on team 7, 367 shots and 4 deaths by the guards.

## In-game test

A plugin case on the test server with a real client: one armed bot faces a team 7 bot 8 units away. The client and
the team 7 bot have mask 255. For about 10 seconds the armed bot did not shoot. When the mask of the team 7 bot went
back to 0, it shot that bot within seconds and never shot the client. A bot only takes a threat in front of its chest,
so a test bot must face the human that it should see.

## Limits

- Bullets that miss can still hit a friend.
- The team rules of the game (score, bases, spawn protection, the team kill tax) still use the team of the player.
- The client is not told: a friend looks like any player of its team.
