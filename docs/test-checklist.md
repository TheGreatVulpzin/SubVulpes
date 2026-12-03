# In-game test checklist

Run these tests with the original client against a server that has the `sv.testroom` plugin.
Type `/test start` and answer `yes` or `no` for each case. Type `/test go` where a case asks for it.
The server writes the result of each case to `logs/`. Send the log after the run.

## 1. Run first: changed or never confirmed

| Case | What to check | Why it is on this list |
| --- | --- | --- |
| `vehicle_color` | The car changes color at each `/test go`. The tires reset. | `object.color` now sends the creation event again. Never tried on the client. |
| `voice_bot` | You hear a two-note tone from the bot within a few seconds. | A bot clip now clears `voice_off`. Never heard in game. |
| `voice_item` | The tone is near the item and silent past 80 units. | Same voice path. |
| `voice_route` | Block, force, then clear rule: silent, far, then near only. | Same voice path. |
| `admin_car` | The car does not float. Color 3, 10 units away, turned 90 degrees. | The height of `/car` in admcmd 0.4.1 is not confirmed. |
| `admin_arm` | An Uzi lands in your hand with a name and with a number. | Needs a run on the new build. |
| `bot_accuracy` | Shots hit, then miss, then the shooter stops. | The arm angle of the bot aim changed. |
| `ai_duel` | Stage 0 shots at the head, stage 1 none, stage 2 at the torso. | Same aim change. Try it in more than one place. |
| `ai_seated` | The bot in the car shoots the bot outside. | Same aim change. |
| `possess_keep` | The body keeps the team of the bot. | New flag `SV_POSSESS_KEEP_TEAM`. |
| `mission_shared` | Both teams hold a slot of the same mission. After the cancel, say if it left both lists. | New call `acquisition` (N78, Murilo). Also answers if `cancel` on the first slot ends the scenario for all. |
| `arm_pose` | Guard, then a punch with one arm, then guard, then the arms go back to the game. | New properties `human.arm_pose` and `human.arm_target` (N79, Murilo). |
| `bot_run` | The bot runs, walks slowly, runs about three times faster than a player, then walks again. | New call `move_mode` and property `human.walk_scale` (N80, Murilo). |
| `possess` | You control the bot, then get your own body back. | `possess` now takes flags. |
| `train_make` | The new train drives to the station and its door opens. | Known client limit: a train made in mid-round may not show. Report what you see. |
| `train_drive` | Brake, release, fast, slow, turn. The state line shows speed and derail. | New facing and derail properties. |
| `train_stop`, `train_speed` | Numbers fit what you see. | Same train properties. |
| `chase_mode`, `chase_effects` | The car chases you. Each effect changes the driving alone. | Driver is ready only 8 ticks after entry. |
| `driver_speed` | The car changes speed at each go. | Same wait. |
| `route_open` | The car follows the route, stops at the end, then drives alone. | The street scan now has three lanes per side. |
| `street_list` | Count and nearest position show. Stand near a street. | Same street scan. |
| `block_set` | The API reports set and clear. Say if you see or feel the block. | Material fallback was added. |
| `input_lock` | The body does not move. The camera may still turn (client limit). | Known client limit. |
| `input_override` | `n81_steer`: the bot car circles, then stops. `n81_human`: your wheel turns for 3 s with no jumps, also for a second player. `n81_yield`: steering takes the wheel back. | Needs `player_input` for the human cases. Passed on 2026-12-02 (driver screen only). |
| Launcher | The Voice Chat switch on the launcher screen works. Plugin download errors show in the window and in `logs\launcher.log`. | Never confirmed by the owner. |

## 2. Chat, sound and display

`chat_all`, `chat_private`, `chat_admin`, `chat_prefix`, `sound`, `sound_tour`, `pitch_scale`, `pitch_octaves`,
`engine_sounds`, `headline_replace`, `headline_add`, `headline_frames`, `looks`, `npc_name`, `npc_speak`.

## 3. Body and items

`teleport`, `health`, `bleeding`, `stun`, `push`, `collapse_threshold`, `item_in_hand`, `magnum`, `one_round`,
`strong_magnum`, `damage_dealt_zero`, `tracer`, `bomb`, `item_grid`, `disown`, `bone_mass`, `trigger_ticks`.

## 4. Cars and bots

`car`, `npc`, `vehicle_exit`, `vehicle_enter`, `car_teleport`, `vehicle_key`, `aim`, `aim_at`, `partial_input`,
`ai_walk`, `ai_threats`, `ai_waypoints`, `ai_target`, `bot_policies`, `remove_bot_body`.

## 5. Economy, missions, shop and phone

`economy_read`, `economy_change`, `add_money`, `mission_read`, `mission_start`, `shop_catalog`, `shop_phone`, `phone_claim`.

## 6. Read-only checks

`read_account`, `read_inventory`, `read_line`, `read_headline`, `props_list`, `account_number`, `connection`,
`level_buildings`, `level_blocks`, `street_map`, `entity_tag`, `storage_counter`, `kicked_count`.

## 7. Settings, engine, plugins and core events

`setting_list`, `setting_bots`, `engine_list`, `config_read`, `plugins_calls`, `core_command`, `login_deny`,
`timer_random`, `world_clock`.

## 8. Last: they remove players or restart the round

`kick` (type `/clearkick` after it), `world_reset`.

## After the run

- Type `/test stop` so the plugin gives back every changed value.
- Run `tests\testroom_tally.ps1 -LogFolder <absolute path to logs>` to see the totals, the cases that do not pass and what changed since the last run.
- Send the newest folder from `logs/`. Remove names, accounts and addresses first.
