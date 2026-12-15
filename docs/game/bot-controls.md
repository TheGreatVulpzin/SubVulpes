# Bot API additions

## Aim posture (N58)

`aim_mode` accepts 0 or 1 for a bot with a consistent body.
After the bot update, 1 sets player `move_mode` 2 and clears input mask 2 and the arm angle, as a real client does when its
player aims (see below). Zero clears that input mask and sets `move_mode` 1.
The player simulation copies the mode to the human on the same tick.
Release and plugin stop restore mode 1 and clear the aim input.
The host binds cleanup to the player reference and the world reset sequence.
A reused slot never receives that cleanup.

Mode 2 sets base walking speed to 0.025 units per tick, or 1.5 units per second at 60 ticks per second.
Mode 1 sets 0.05 units per tick, or 3 units per second.
Input mask 8 multiplies either speed by 0.625.
These are speed targets in the existing walk code. This change does not change that code.
The original client was not tested. Client effect unknown.

**The posture of a real client (2026-12-12).** Until then `aim_mode` 1 also set input mask 2 and an arm angle
(`input_extra[0]`, the `arm_axis` of the human) of 1.56. Mask 2 turns the chest straight (`human_arms.c`), which left the gun
0.78 rad off the view, and the arm angle put a two-handed gun back on the view (measured 2026-11-13 with `tests/duel_probe.c`).
But the arm angle turns the chest and the head by half of it each, so the head looked 1.6 rad away from the view, and
`ai_assessthreats`, which sees only in front of the head, hardly ever saw an enemy. A one-handed gun (Uzi, Magnum, 9 mm) turned
the other way, 1.565 rad off the view, and never hit.

A probe plugin read a real player of the original client who aimed with each gun: the client sends walk mode 2, input mask 2
off and arm angle 0. In mode 2 the chest turns the gun onto the view by itself (swing pi/4, the other way for a one-handed gun),
and the head stays on the view. `aim_mode` 1 now does the same. The same probe on a bot (rad, at rest):

| Reading | Real player aiming | Bot, old `aim_mode` | Bot, new `aim_mode` |
| --- | --- | --- | --- |
| Head minus view | 0.044 to 0.049 | 1.61 | 0.049 |
| Gun minus view, AK-47 / M-16 / MP5 | 0.011 (M-16) | 0.004 to 0.007 | 0.009 to 0.013 |
| Gun minus view, Uzi / Magnum / 9 mm | 0.000 to 0.002 (Magnum, 9 mm) | 1.564 to 1.566 | 0.000 to 0.001 |

With a plugin that aims the bots and keeps them in the posture, the bots saw their targets again: 1164 shots with all six guns
in 6 minutes, against 422 (almost all with pistols) with the old posture.
A bot does not fire at a human of its own team that stands in its line of fire (`friend_in_line` in `player_ai.c`). In the world mode every human starts in team 7, so two bots in the same team never shoot each other. Put the target in another team.

## Driver chase (N59)

`chase_mode(owner, bot, enabled)` appends a method to `SvGameAi`, capability 3, version 1.
It accepts 0 or 1 during a safe callback on the server thread, with a ready world.
A non-bot returns `SV_DENIED`. A stale or wrong-kind reference returns `SV_NOT_FOUND`.
A bad value returns `SV_INVALID`. A missing car driver returns `SV_STATE`.
The body and car must be active. The car must have health above zero, type 0 to 9, and 1 to 7 seats.
Seat zero and the car driver link must identify this bot.
An unsafe callback or a wrong thread returns `SV_STATE`.

The last plugin writer owns cleanup. The host saves the first value, reference and reset sequence.
Stop restores that first value when the same bot still holds the last written value.
A chase that the game sets stays active. A request to clear that chase returns `SV_DENIED`.
The method allocates no memory and needs no restart.
It changes the existing driver behavior without a new packet.
The original client was not tested. Client effect unknown.

## Chase effects (N65)

`chase_effects(owner, bot, parts)` appends a method to `SvGameAi`, capability 3, version 1.
It switches the four effects of a chase one by one: `SV_CHASE_SPEED` (a higher target speed and a shorter gap to the car ahead),
`SV_CHASE_LATERAL` (a lateral limit of 32 in place of 16), `SV_CHASE_LANE` (a lane change when a car is ahead) and
`SV_CHASE_LIGHTS` (no stop at a red light). `SV_CHASE_ALL` is the same as `chase_mode` 1. Effects 0 switches the chase off.
A bit outside `SV_CHASE_ALL` returns `SV_INVALID`. Every other rule, result and cleanup is the rule of `chase_mode`.
In the game, `Player.ai_chase` is 0, 1 (all four, as the scenario writes it) or a mix of the bits in `src/game/ai_car.h`.
The value 1 and the value 0 behave as before. The test checks the stored value of each mix and the full chase,
and it does not measure the driving of each part alone.

## Street list (N67)

`street_list(owner, position, radius, filter, out, capacity, count)` appends a read to `SvGameAi`, capability 3, version 1.
It is `street_near` with more than one answer. It gives up to `capacity` candidates (1 to 8), the nearest first, at most one for each lane.
The filter may be NULL. Then it is the filter of `street_near`: both road directions, a human gap of 4 units and an object gap of 16 units.
`kinds` is a mix of `SV_STREET_ALONG_X` and `SV_STREET_ALONG_Z`. `human_gap` and `object_gap` are the least distance from a candidate to any human and to any object, from 0 to 64 units.
A gap of 0 turns that check off. The other bounds, the sample rule and the failure results are the rules of `street_near`.
`*count` gets the number of candidates. With none, the call returns `SV_NOT_FOUND` and `*count` is 0. A kind of 0, a bit outside `SV_STREET_ANY`, a gap outside 0 to 64,
a capacity outside 1 to 8 or an `out` entry with a short size returns `SV_INVALID`. `out` stays unchanged on every error.
`street_near` now calls the same scan with a capacity of 1, and the `n-roads` test checks that its answers did not change.

## Input lock of a player (N71, N74)

`input_lock(owner, player, parts)` appends a method to `SvGameWrite`, capability 2, version 1.
It holds the input of a real player. `parts` is a mix of `SV_INPUT_LOCK_BODY` and `SV_INPUT_LOCK_VIEW`, or 0 to end the lock.
The body part keeps the four movement axes and the buttons at 0, so the body does not walk, jump or shoot.
The view part keeps the yaw, the pitch and the two arm angles at the values that the player has when the lock starts.
The main loop calls `sv_input_lock_apply` after `serverrecv`, so the held values replace the input that the client sent in the same tick.
Item actions and menu choices in the packet still run, because the server reads them before the lock. A plugin cannot cancel them with this call.
A bot returns `SV_DENIED`: use `override_input`. A player that another plugin locks returns `SV_CONFLICT`. A stale reference returns `SV_NOT_FOUND`.
`parts` outside 0 to 3 returns `SV_INVALID`. A call outside a safe callback returns `SV_STATE`.
The lock ends when the plugin stops, when the player leaves, or when the round resets.
The lock wins over an `input_override` (N81) on the same player: the server writes the overrides first and the locks after them.
Client test of 2026-11-12: the body part works. The body does not move. The view part does not lock the camera on the screen of the player. The player still turns the camera freely.
The client reads its own mouse for the camera, and the server has no known packet that sets it. The view part still holds the server view: the yaw and pitch that other players see and that the server uses for the body. A plugin cannot lock the camera of a client with this call.
The view part also covers the camera need of N74 for a player. For a bot on foot, `aim_at` and `override_input_partial` with the view part turn the body,
because the game copies the view to the body on each tick. A one-time write of the body angle would be undone on the next tick, so N74 has no separate property.

## Voice routing (N48)

`voice_route(owner, speaker, listener, mode)` appends a method to `SvGameWrite`, capability 2, version 1.
It sets who hears whom. `mode` is `SV_VOICE_DENY`, `SV_VOICE_FORCE` or `SV_VOICE_DEFAULT`.
- `SV_VOICE_DENY`: the listener never hears the speaker.
- `SV_VOICE_FORCE`: the listener hears the speaker at any distance, in one of its 8 voice slots.
- `SV_VOICE_DEFAULT`: the call ends the rule.

The listener must be a real player. A bot listener returns `SV_DENIED`. A rule of another plugin for the same pair returns `SV_CONFLICT`.
256 rules at most exist, and the next one returns `SV_LIMIT`. A stale reference returns `SV_NOT_FOUND`.
The server asks `sv_voice_mode` inside `calculateplayervoice`, so the 8 slots and the radio logic do not change. A radio is not changed by a rule.
A rule ends when the plugin stops, when one of the two players leaves, or when the round resets.
Client effect unknown: the client may fade a voice by the distance that it knows.
No automatic test drives `server.c`. A test in `n-bots` checks the results of the call only. Check the sound in the game.

## Voice sounds (N47)

`voice_play(owner, source, file, size, flags, range, listener)` and `voice_stop(owner, source)` append two methods to `SvGameWrite`, capability 2, version 1.
A plugin plays a sound as a voice. `file` is the content of a WAV file. The plugin reads the file from its own folder and gives the bytes.
A server owner who wants a custom sound puts a WAV file in the folder of a plugin. No tool and no conversion step is needed.

**The file.** PCM of 8, 16, 24 or 32 bits, or float of 32 or 64 bits. 1 to 8 channels, 1000 to 384000 Hz, at most 30 minutes and 64 MB.
The server mixes the channels to one, resamples to 8000 Hz with a low-pass filter at 3600 Hz, and encodes with Speex narrowband at 15 kbps.
This is the format that the client sends. The recordings of a real session show it: every frame with sound has 38 bytes, mode 1, and starts with the bits of Speex narrowband mode 5.
Other file types (MP3, Ogg) are not read. Convert them to WAV first, for example with `ffmpeg -i sound.mp3 sound.wav`.

**The work.** A worker thread makes the frames, so a long file does not stop the game. The sound starts when the work is done.
The server keeps the result of the last 8 sounds in a cache (16 MB at most), so a sound that plays again starts at once.
The host copies the file, so the plugin may free its own copy. The host sends one frame every 20 ms. The server tick is 16 ms, so a tick sends 0, 1 or 2 frames.
A plugin does not keep time. The sound ends when it is done, or it starts again when `flags` has `SV_VOICE_LOOP`.

**A bot as the source.** The sound comes from the body of the bot. The normal distance of 256 units and the rules of `voice_route` decide who hears it.
`range` and `listener` must be 0, or the call returns `SV_INVALID`. A real player as the source returns `SV_DENIED`, because the frames of the client use the same ring.

**An item as the source.** The sound comes from the position of the item, so a plugin puts a sound at any place when it puts an item there.
The item is the radio of the voice slot. `range` is the distance at which the sound is heard. 0 gives 256, and any finite number from 0 up is valid, with no upper bound.
`listener` is one real player that hears it, or 0 for every player. The rules of `voice_route` do not apply to an item.
If the item moves, or a human holds it, the sound follows the item.

A second sound on the same source replaces the first one. A source that another plugin plays on returns `SV_CONFLICT`.
8 sounds at most play together, and the next one returns `SV_LIMIT`. A source or a listener that is gone returns `SV_NOT_FOUND`.
A file that is not a usable WAV file, a bad flag or a bad range returns `SV_INVALID`. `voice_stop` returns `SV_OK` also when no sound plays.
A sound ends when it is done, on `voice_stop`, when the plugin stops, when the source is gone or when the round resets.
A listener has 8 voice slots, and a sound takes one while it is heard. Near players take the other slots first.

**The option voicechat.** The game sends no voice at all when `voicechat` is off, and it is off by default. The default `config.txt` of the launcher has `voicechat=1`, and the Voice Chat switch in the launcher settings sets it. A server owner who edits the file by hand adds `voicechat=1`.
`voice_play` still returns `SV_OK` with the option off. The server writes one warning to the log the first time that a plugin plays a sound with the option off.

**The Speex source.** The encoder is the Speex library (BSD license, Xiph.org). Its source is not in the repository. Run `tools/voice/fetch_speex.ps1` once.
It downloads Speex 1.2.1 from the `xiph/speex` repository, checks the SHA-256 and puts the files in `third_party/speex`. CMake finds them and builds the encoder.
A server that was built without them still works, and `voice_play` returns `SV_INCOMPATIBLE`. The official builds in CI and in the release have the encoder.

**Tests.** `voice-encode` encodes tones in nine WAV forms (8 kHz mono, CD stereo, 48 kHz, 8, 24 and 32 bits, both float widths), decodes the frames with the Speex decoder
and checks the pitch and the loudness, the frame size and mode bits, a tone above the voice band, and bad files. `n-bots` checks the pacing (three frames in three ticks),
the frame bytes, the end of the sound, the loop, the cache path and the item emitter. No test runs the packets to a client.
Client effect unknown: nobody has played a sound of a plugin with the original client,
and nobody has seen how the client plays the voice of an item that is not part of a linked phone pair.

## Train speed (N49, in part)

`train_speed(owner, locomotive, throttle)` appends a method to `SvGameWrite`, capability 2, version 1.
It sets the target speed of a locomotive (type 12). `throttle` is any finite number from 0 up, with no upper bound. The game uses 0.4.
A high value is not tested: the train is a box held by bonds, and a high speed may break a bond or leave the track.
A target of 0 brakes the train anywhere. The door face of the locomotive follows the real speed, so a train that stops opens its door.
A value of -1 gives the control back to the game. A value that is not a finite number, or is below 0 (other than -1), returns `SV_INVALID`.
A bogie (type 13) and every other object return `SV_DENIED`. A locomotive that another plugin controls returns `SV_CONFLICT`.
8 locomotives at most can have a setting, and the next one returns `SV_LIMIT`.
The code of the locomotive in `objects.c` calls `sv_train_throttle` once for each tick.
The setting ends when the plugin stops, when the locomotive is gone, or when the round resets.
Client effect unknown. The test checks the results of the call only, not the movement of the train.
The property `train.stop_ticks` holds a train at a station or sends it on. See the [property table](../plugin-game-api.md).

## Train create and remove (N49)

`train_create(owner, piece, station, locomotive)` and `train_remove(owner, locomotive)` append two methods to `SvGameWrite`, capability 2, version 1.
The game moves every locomotive between two station pieces of the track: 74 and 28. A train has no other route.
`train_create` makes a locomotive (type 12) and two bogies (type 13) tied to it with bonds. The locomotive stands on the track piece `piece`,
1.625 units above its center, and faces `station`: `SV_TRAIN_STATION_A` (piece 74) or `SV_TRAIN_STATION_B` (piece 28). It then drives to that station.
The call writes the entity of the locomotive to `locomotive`. It writes 0 when it fails.
Before the first object exists, the call checks that the room is there: three free object slots, the particles and the bonds of the three objects.
A missing piece gives `SV_LIMIT`, so no half train is made. At most 8 locomotives exist, and the next one gives `SV_LIMIT`.
`SV_INVALID` is for a station other than the two, a piece outside the track, a track with fewer than 75 pieces, or a null result pointer.
A piece that is not a rail lets the train fall. The call does not check the kind of the piece.
A train does not end when the plugin stops. End it with `train_remove` or let the round reset.
`train_remove` sets the life of the locomotive and of its two bogies to 0 in the same call, so no bond points to a particle that is gone.
A bogie and every other object give `SV_DENIED`: one piece alone would leave a broken train. A stale reference gives `SV_NOT_FOUND`.
Client effect unknown: the client reads the object events, and it may not draw a train that it has not seen.
A test in `n-bots` makes a train, counts the three objects, removes it, and fills the 8 places. The movement of the train is not tested.

## Train off the track (N49)

A train is a physical object. Its wheels press on the track pieces, and the game holds it on the rails with contact bonds only while a wheel touches a piece.
A train at a high speed, a hit or a bad `train_create` can leave the track. The game has no rule for it: the train then falls or lies still, and nothing brings it back.
The host now notes the last tick at which the wheels of a locomotive touched a track piece, and gives two read only properties (see [the property table](../plugin-game-api.md)):
`train.off_track_ticks` is the number of ticks since that contact, and `train.derailed` is 1 when the number is 96 or more (3 seconds) or when the locomotive lies on its side.
A resting or moving train on the track touches a piece on every tick, so the value stays near 0.
The host does not act. A plugin polls `train.derailed`, for example once each second, then it calls `train_remove` or tells the players. The host writes no event, so a plugin that wants one polls.
Limits: a train that the host never saw touch the track reads 0 until its first contact, except a train from `train_create`, which counts from its creation. The 96 ticks and the 0.3 tilt are choices of this API, read from the code and not tested in the game.

**The way of a made train (2026-11-14).** A probe plugin measured the trains of the game in the real server. They all drive the same way around the loop: from a piece to the piece with the next lower number, and from piece 0 to the last piece. `train_create` faces the new train toward that next piece, so it starts forward. A straight line to the station sent it backward at the start.
A train stops when it comes within 128 units of its target piece, so a train that starts nearer than that stands still at once. A piece 18 pieces before station A (piece 92) gives about 250 units of drive. A train made on top of a train of the game, for example on piece 2 just after the round starts, collides with it and bounces.
`train.derailed` read 0 for a train on the track and counted up for a train that no wheel touched.

**Client test of 2026-11-12 and 2026-11-13: the original client does not show a train that `train_create` makes.** A player saw a train for half a second, and then it vanished. Another player saw it once and a third never saw it. An engine sound of a car stayed after `train_remove`.
The reason, read from the code: the creation event of an object carries the type and the color only (`createevent_createobject`). The client makes its own trains when it sets up the round, and it ties the locomotive to its two bogies there. A train that the server makes in the middle of a round has no such tie on the client.
The server also sends the state of the 16 objects with the best score only (2 full, 6 coarse, 8 place), by distance, so a far train is seldom sent.
The server side works: the train drives, the speed and stop properties work, and `train.derailed` reads it. Use `train_create` for the server logic and for a modified client such as OverRosa. With the original client, a train that a plugin makes can be invisible or ghostly until the round resets.

## Driver speed (N64)

`driver_speed(owner, bot, speed)` appends a method to `SvGameAi`, capability 3, version 1.
It sets the base target speed of a bot that drives a car. The unit is the distance in one tick.
The default is 0.33, and a chase car uses 0.5 or 0.67. The game scales the base by the turn of the road, so the car slows in curves.
`speed` is any finite number from 0 up, with no upper bound. A high value is not tested. -1 gives the control back to the game.
The brake before a crossing, the red light and the cars ahead still lower the speed. The stuck logic does not change.
The call works with chase mode: the value replaces the base of both modes, and the chase effects for lanes and lights stay.
A bot that does not drive a car returns `SV_STATE`. A stale reference returns `SV_NOT_FOUND`. A bad value returns `SV_INVALID`.
The setting is part of the bot control lease. Release, plugin stop, slot reuse and world reset clear it.
The server drives the car, so no client effect is expected.

## Walk mode and walk scale (N80)

`move_mode(owner, bot, mode)` appends a method to `SvGameAi`, capability 3, version 1.
The game makes every bot walk: it writes `move_mode` 1 in the setup and nothing changes it, while a client sends the
mode of a player. Mode 0 runs (target speed 0.15 in each tick), 1 walks (0.05) and 2 walks slowly (0.025).
The method sets the mode of a bot on foot after each bot update, and the player simulation copies it to the human.
-1 ends the setting and gives mode 1 back at once. `aim_mode` 1 keeps the last word, because mode 2 is the posture of
the aim: a bot that aims walks slowly, and `aim_mode` 0 gives the chosen mode back. The setting is part of the bot
control lease. Release and plugin stop end it and set mode 1. After slot reuse or a world reset the game keeps the mode
that the record has, as for `aim_mode`. A human returns `SV_DENIED`, a bot with no body returns `SV_STATE`, a stale
reference returns `SV_NOT_FOUND`, and a mode other than -1, 0, 1 or 2 returns `SV_INVALID`.

The property `human.walk_scale` (float, get and set, 0.25 to 3, default 1) changes the speed of the walk itself, in
`human_walk` of `humans.c`. A standing body moves toward the target speed of its mode, but the change in each tick has
a limit, and 5% of the speed goes in each tick. Both together stop a body that runs near 0.089 in each tick, well below
the target of 0.15. The scale multiplies the target speed and scales the limit the same way: the step that picks the
limit is divided by the scale, and the limit is multiplied by it. So the top speed is the scale times the speed of the
game, and the body reaches it in the same number of ticks. With 2 a running bot moves near 0.18 in each tick. With 1 the
code runs as before. The leg phase follows the real speed. The balance, the muscles and a fall do not change, so a fast
body can trip more, and above about 0.5 in each tick it may pass a thin wall in one tick: the bound of 3 keeps a running
body near 0.27.

Only a body with no player or with a bot takes a scale. The client of a real player moves its own body and would fight
the server, so a write for that body returns `SV_DENIED`, and a body that a player takes later (`possess`) walks at the
speed of the game while the player holds it. The scale belongs to one human reference in one world: a new human in the
slot and a world reset start at 1. The last plugin that writes it owns it, and its stop gives 1 back.
`add` returns `SV_DENIED`. The server moves the body, so the original client sees the new speed through the usual bone
updates. A playtest on the 0.24 client showed a bot that runs at scales 1 to 3, and at 3 it did not trip. Other clients were not tested.

## Teammate mask (N83)

The property `human.ai_friend` (int, get and set, 0 to 255, default 0) makes bots take a human as a teammate. Bit t is
player team t (`Player.team`), and 255 means every bot. The game picks threats in `ai_assessthreats` of `player_ai.c`:
every living human with a player of another team that the bot can see. The team of a player also sets the clothes that
the client draws, so a plugin that wants civilians in team 7 (the clothes of a civilian) that bots leave alone needs a
rule apart from the team. With the bit of the team of the bot set:

- The bot never takes the human as a threat, and a threat on it leaves the list at once. Without that, the bot would
  keep the threat and shoot until the threat level cools down.
- The bot holds fire when the human stands in the line of fire (`ai_friend_in_line`), as it does for a teammate.
- A target that a plugin gives with `SvGameAi.target` still wins: the host puts it back after each perception scan.
- Bullets that miss can still hit the human, and the human keeps its own team for every other rule of the game (score,
  bases, spawn protection, the team kill tax).

Any body takes a mask, also the body of a real player (for example a disguise for one company). The mask belongs to one
human reference in one world: a new human in the slot and a world reset start at 0. The last plugin that writes it owns
it, and its stop gives 0 back. To make a human a threat again after it attacks, a plugin writes 0, for example on a shot
or damage event. `add` returns `SV_DENIED`, a value out of range returns `SV_INVALID`, and a reference that is not a
human returns `SV_NOT_FOUND`. Clients get no update: the clothes and the name follow the team as before. A plugin finds
the row with `props->find`; on an older server the row is absent and the call returns `SV_NOT_FOUND`.

## Aim noise and sight range (N68)

`accuracy(owner, bot, scale)` and `sight_range(owner, bot, range)` append two methods to `SvGameAi`, capability 3, version 1.
They work for a bot on foot. The game does not aim at the true position of an enemy.
It keeps a noisy estimate. The noise shrinks while the bot sees the enemy for longer, and it grows with the distance.
`scale` multiplies the noise. 1 is the game rule, 0 is a perfect estimate, and 4 is four times as noisy.
`range` is the distance at which the bot looks for enemies. The game uses 128.
Both values are any finite number from 0 up, with no upper bound. -1 ends the setting.
The bot still needs a clear line to the enemy, and the enemy must be in front of the bot.
The reaction speed, the shot chance and the fire cone do not change. Use `shot_chance` for the hesitation to fire.
A human returns `SV_DENIED`, a bot with no body returns `SV_STATE`, a stale reference returns `SV_NOT_FOUND`,
and a bad value returns `SV_INVALID`. Both settings are part of the bot control lease.
Release, plugin stop, slot reuse and world reset clear them.

## Open street route (N64)

`street_route_open(owner, bot, points, count, end_action)` appends a method to `SvGameAi`, capability 3, version 1.
It is `street_route` for a route with a start and an end. It has 2 to 64 points, and each point joins the next one. The last point does not join the first.
At the end of the last road the driver does the end action. `SV_ROUTE_STOP` brakes and holds the car until the plugin gives a new route or calls `release`.
`SV_ROUTE_RELEASE` gives the car back to the default AI. An end action that is neither returns `SV_INVALID`.
Every other rule, bound and result is the rule of `street_route`, and the cleanup when the plugin stops is the same.
The test checks the points that the game reads at each crossing, the end of the route for both actions, and the brake of the stop. It does not drive a car along the route.

## Aim at a target (N68, N61)

`aim_at(owner, bot, target, ticks)` appends a method to `SvGameAi`, capability 3, version 1.
The target is a point (`SV_AIM_POINT`) or an entity (`SV_AIM_ENTITY`): a human, or a vehicle or another object.
For `ticks` updates (1 to 3600), after the default AI has run, the call turns the yaw and the pitch of the bot to the target.
The angles are the angles that the AI uses for a threat in `player_ai.c`: `atan2(dx, -dz)` for the yaw and `atan2(-dy, sqrt(dx*dx + dz*dz))` for the pitch,
measured from the head bone of the bot, with 0.5 units taken from the height. For a human target the point is the torso, or the head when the perception is 1.
The aim ends when the entity is gone, after `ticks` updates, or with `release`. It does not fire. A plugin fires with `override_input_partial`.
It works for a bot on foot and for a passenger in seat 1 to 3. A driver, a bot with no body, or a seat that is not a passenger seat returns `SV_STATE`.
An entity that is gone returns `SV_NOT_FOUND`. A bad kind, a point outside the map, a short target and `ticks` outside 1 to 3600 return `SV_INVALID`.
`override_input_partial` takes the buttons and the view of a passenger in seat 1 to 3, and no axes: the axes of the driver drive the car.
The test checks the angles of a point, of an entity and of a passenger against the formula, and that the aim ends. It does not show that the game moves the arm of a passenger the same way.

## Partial input override (N76)

Legacy: new plugins use `input_override` (N81). It holds each axis alone, works for a driver and for a real player, and wins over this call.
`override_input` and `override_input_partial` stay for old plugins.

`override_input_partial(owner, bot, input, parts, button_mask, ticks)` appends a method to `SvGameAi`, capability 3, version 1.
It is `override_input` for some parts of the input. `parts` is a mix of `SV_AI_PART_AXES`, `SV_AI_PART_BUTTONS` and `SV_AI_PART_VIEW` (yaw and pitch).
For the buttons, `button_mask` says which bits to replace. The other bits stay with the default AI.
The default AI runs first, and the chosen parts go over its result for each of the `ticks` updates.
All parts with all button bits (`SV_AI_BUTTONS_ALL`) are the same as `override_input`, which skips the default AI.
The aim policy of `aim_mode` keeps the last word on button bit 2. A bot in a vehicle returns `SV_CONFLICT`, as for `override_input`.
`parts` 0, a bit outside `SV_AI_PART_ALL`, a button bit outside `SV_AI_BUTTONS_ALL`, a null input and `ticks` outside 1 to 3600 return `SV_INVALID`.
The test checks that the default AI runs, that the chosen axes, button bits and yaw go over it, and that the effect ends after the given updates.

## Input override (N81)

`input_override(owner, player, values, parts, button_mask, ticks, flags)` and `input_override_state(owner, player, out)` append two methods to
`SvGameWrite`, capability 2, version 1. They put plugin values over chosen parts of the input of any player: a bot, or a real player.
The steering of a car is the main use: the default AI and the street routes drive a car only along a lane line, so a plugin cannot aim a car at a point.

`parts` is a mix of `SV_INPUT_AXIS_0` to `SV_INPUT_AXIS_3` (each axis alone), `SV_INPUT_BUTTONS` (only the bits of `button_mask`) and `SV_INPUT_VIEW`
(yaw and pitch). The other parts keep the input of the client or of the default AI. On foot, axis 1 walks sideways and axis 3 walks forward.
In the driver seat, axis 0 is the shifter, axis 1 the steering, axis 2 the gear pedal and axis 3 the throttle, which brakes below 0 (`human_invehicle` copies
the four axes to `drive_input`, and `car_pick_gear` and `car_steer` in `vehicles.c` read them). Axis 0 takes -2 to 2, because the reverse gear needs 2.
The other axes take -1 to 1. The input mode does not change: the simulation copies the axes of a body in a car only with input mode 2 or 3.

Order in a tick. The default AI of the bots runs first. Then the server reads the packets of the clients. `sv_input_apply` then writes the overrides,
then the input locks, and keeps a copy of the result. The simulation runs after it. So an override wins over the default AI, the street route, the chase,
`override_input` and `override_input_partial` on the parts that it holds. The old override keeps the parts that the new one does not hold.
`input_lock` wins over an override, because it is the tool of an administrator. The route and the other controls of the ai table live in their own slot:
a plugin that owns the route of a bot and another plugin that owns the steering of that bot do not conflict. `release` of the ai table does not end an override.

Owners and limits. One plugin at a time holds the override of a player. Another plugin gets `SV_CONFLICT`, and `input_override_state` shows it as
`SV_INPUT_OWNER_OTHER` with no values. A bot needs the capability `ai`. A real player needs the capability `player_input` (bit 15, no table), which an
administrator approves apart from `ai`. `ticks` is 1 to 3600 for a bot and 1 to 600 for a real player: a fixed limit of the core, so a plugin must renew the override.
`parts` 0 ends the override of the plugin.

Yield. For a real player, `SV_INPUT_YIELD` ends the override when the player moves a part of it, and `SV_INPUT_YIELD_PART` ends only the moved parts.
The packet code calls `sv_input_client` right after it reads the input of a client, before any override is written, so the check sees the player and not the plugin.
The server keeps the last input of each client. A move is a change from the input of the client when the override started: the last packet before the
start, or else the first packet after it. Each axis counts when it moves by more than 0.1 from its start value, and the view when it turns by more than
0.02 rad. So a player who already holds the throttle or the wheel when the override starts keeps it, and letting go of it is a move. For the buttons of
`button_mask` a move is a new press, so a button that is down at the start does not count. A tick with no packet is not a move.
A renewal by the same plugin keeps the start input, but it also takes back the parts that the player moved and clears `yielded`. A plugin that wants to
respect the player reads `yielded` (or `ended` with `SV_INPUT_END_YIELD`) and stops renewing those parts, as the SDK drive helper does.
The flags on a bot return `SV_INVALID`.

End. The override ends after `ticks` writes, when the plugin stops, when the player leaves, when the round resets, when the body dies (health 0 or less),
and when the body changes its seat or vehicle, leaves a vehicle or enters one. When the override of a bot ends, the axes and buttons that it held go back to 0
before the next run of the default AI (`sv_input_before_ai`), because the AI of a driver with no route writes only the gears and would keep the plugin values.
When the override of a real player ends, the parts that it held get the last input of its client back, because a late packet would leave the plugin values
in place for some ticks. A packet in the same tick already put the input of the client there, and wins. After the time limit, the last write stays for that
tick and the input comes back in the next one.

State. `input_override_state` gives the owner, the parts, the mask, the ticks that are left, the flags and the values of the own override, the parts that
the player took back (`yielded`) and the reason of the last end (`SV_INPUT_END_TICKS`, `_YIELD`, `_BODY`, `_PLUGIN`), the place of the override and
`applied`: the input that the simulation of the last tick used. `applied` needs the capability `read`, as `SvGameRead.player` gives the same fields only
with `read`; without it `applied` is 0. Position, direction and speed of a car come from `SvObjectState`.
`SvObjectState` does not grow, because the read call refuses an output shorter than the current record, and an old plugin would get `SV_INVALID`.
States such as arrived, stuck or lost are plugin policy: a plugin or an SDK helper computes them from these values with its own limits.

Errors. A stale reference returns `SV_NOT_FOUND`. A missing capability returns `SV_DENIED`. A player with no living body returns `SV_STATE`.
A bit outside `SV_INPUT_ALL` or `SV_INPUT_YIELD_ALL`, a flag on a bot, `button_mask` 0 with the buttons, a button bit outside `SV_INPUT_BUTTONS_ALL`,
`ticks` out of range, a short or null input and a value out of range return `SV_INVALID`. A call outside a safe callback returns `SV_STATE`.

Client effect. The original client predicts the movement of its own body and car. The server does not know if the client fights an override of a
real player, as it may fight `input_lock` and teleports. A modified client (OverRosa) could take the server input for its prediction, or turn the prediction
off while a plugin drives. Client test: drive a car, run the test room case `n81_human` (the wheel turns full for 3 seconds), once slow and once fast.
Look for jumps or a car that snaps back on your screen, and ask a second player to watch, because the second player sees what the server computes.
Then run `n81_yield` and steer: the wheel must come back at once. Bots have no client, so their overrides have no such effect.
Client test of 2026-12-02 on the 0.24 client, with the test room cases: on the screen of the driver the car turned smoothly while the server held
the wheel, with no jumps and no snap back. Only the screen of the driver was checked. `n81_yield` gave the wheel back when the player steered,
`n81_cleanup` ended the override with reason 3 when the player left the car, `n81_steer` stopped the bot car after the end, and `n81_weave` made a
traffic car weave while its AI kept the throttle, then return to its lane.

The test `n-input-api` runs two real plugins in seven modes (normal, without `player_input`, without `ai`, without `read`, reset, stop and leave)
and checks each axis, the reverse gear, the input mode, the conflict, the ai control of another plugin,
the old partial override, the lock, the applied input, both yields, a button press, a renewal, the end by seat, by death, by time, by stop, by reset and by a
player that leaves, the 0 of the parts after the end of a bot override, the input of the client after the end of the override of a real player with a late
packet (by the plugin, by time, by seat, by death and by stop), a yield that starts while the player holds the wheel and the throttle, a renewal after a
yield, `applied` without `read`, and the refusals with and without `ai` and `player_input`.

### Drive helper of the SDK (`sv_drive.h`)

`sv_drive.h` is a public header with no table of the host. Its functions are `static` inline code that compiles into the plugin, and they call only
`SvGameRead` and `input_override`. Steering policy belongs in plugins, not in the core, so a fix to the helper needs a rebuild of the plugin, not of the server.
A plugin that needs another policy copies the header and changes it.

A plugin calls `sv_drive_point(drive, point)` or `sv_drive_follow(drive, target)` once in each tick for each car. `sv_drive_point` is made of
small parts, each one public and tested alone:

1. `sv_drive_car` reads the player, the body (seat 0 of a vehicle) and the car;
2. `sv_drive_yielded` says when a real player took the wheel back (`SV_DRIVE_YIELDED`);
3. at the point (flat distance at most `arrive_radius`) without `SV_DRIVE_STOP_AT`, the helper gives the wheel back at once (`sv_drive_stop`), so the
   lease does not keep the throttle on: a bot gets 0 for the held parts and a real player gets the input of the client (#6);
4. `sv_drive_build` turns the wheel toward the point with the steering law of `ai_playercar` (`sv_drive_steer`: the side of the direction to the point in
   the frame of the car, full lock for a point within 45 degrees of the tail), and sets the throttle with `OFFROAD` or `STOP_AT`;
5. the override is renewed for `lease` ticks (default 4, 2 to 60), so one missed tick does not give the wheel back;
6. `sv_drive_check_stuck` counts the ticks below `stuck_speed` while the car should move: the helper throttle, or else the throttle of the last tick as
   `SvGameRead.player` gives it (`applied` of `input_override_state` needs `read` since #6, and the helper does not use it).

The states: `SV_DRIVE_ACTIVE`, `SV_DRIVE_ARRIVED`, `SV_DRIVE_STUCK`, `SV_DRIVE_LOST` (a target that is gone or has no health), `SV_DRIVE_YIELDED` or
`SV_DRIVE_ERROR` (`drive->result` holds the API result, for example `SV_CONFLICT`, or `SV_INCOMPATIBLE` on a server without N81).

`sv_drive_follow` aims at a player (through its body), a human or an object, `lead_ticks` ticks ahead along its velocity. For a human in a vehicle the
helper takes the velocity of the vehicle, because the game moves a seated body with bone 0 (`human_invehicle`) and not with `Human.vel`.

The flags of `SvDriveConfig`:

- `SV_DRIVE_OFFROAD` also holds the throttle (`throttle`), so the car leaves the lanes. Without it the throttle stays with the AI and its route.
  A bot with no route needs it, because its AI writes no throttle.
- `SV_DRIVE_STOP_AT` brakes (throttle -1, wheel straight) from the stopping distance before the point, `speed * speed / (2 * brake)`
  past `arrive_radius`, and holds the car still there. `config.brake` (default `SV_DRIVE_BRAKE`) is 0.004: on the real server a car at 0.2 in each tick stopped in about
  6 units with the throttle at -1.
- `SV_DRIVE_KEEP_ROUTE` gives the wheel back at once when the drive gets stuck or loses its target. Without it the helper keeps the wheel until the
  plugin calls `sv_drive_stop`.
- `SV_DRIVE_YIELD` passes `SV_INPUT_YIELD` for a real player, and nothing for a bot. Since #6 a move is a change from the input at the start, so a
  player who holds the throttle when the autopilot starts keeps it. After `SV_DRIVE_YIELDED` the helper writes nothing until the plugin calls
  `sv_drive_init` again: the player keeps the car, and a plugin offers the autopilot again only on a new request of the player.

The helper holds only the wheel and the throttle. It never holds the shifter or the gear pedal, so it does not back a stuck car out. A plugin that wants
that calls `input_override` itself: axis 0 at 2, axis 2 at 1 and a throttle above 0 give the reverse gear (#6).

The parameters and locals of the helper start with `sd_`, so they never hide a global of the plugin that includes it: MSVC warns (C4459) and a plugin
that builds with `/W4 /WX` would stop. The test room of a plugin author found it with a global `config`.

The test `sdk-drive-helper` (`tests/sdk_drive_test.c`, `tests/sdk_drive_names.c`) runs the helper with fake tables and a simple car that turns as the
real server does. Its fake `input_override_state` gives `applied` as 0, as for a plugin without `read`. It checks the law; a drive to a point to the
side and behind, with the wheel given back at the point and the car slowing after it; the wheel alone; the brake at the point; `KEEP_ROUTE` on stuck
and on a lost target, and the wheel kept without it; stuck with the helper throttle and with the AI throttle; a moving human with a lead, a human in a
car with the lead of the car, a player through its body, and a lost player, human and object; the yield of a real player; a conflict; a body out of seat
0; a server without N81; the lease bounds; `sv_drive_stop`; and each part alone (`sv_drive_build`, `sv_drive_braking`, `sv_drive_check_stuck`,
`sv_drive_yielded`). `tests/sdk_drive_names.c` declares globals with common names (`config`, `result`, `drive`, `car`, ...) before the header and builds
with `/W4 /WX`. Removal proofs: without the stop at the point, the stuck count from the input of the player, the velocity of the car of a target,
`KEEP_ROUTE` or the sign of the wheel, the test fails; with one parameter named `config` again, `sdk_drive_names.c` does not build.

On the real server on 2026-12-02 a test plugin drove traffic cars off the road with `SV_DRIVE_OFFROAD` to points 40 to 60 units away: 3 of 5
arrived within 5 units, and the 2 others hit an obstacle and gave `SV_DRIVE_STUCK`. On 2026-12-03, with `SV_DRIVE_STOP_AT` and the braking distance,
3 of 6 cars arrived at 0.14 to 0.17 in each tick, stopped within 5 units of the point and stood still for 5 seconds (no backward speed above 0.002);
the 3 others hit an obstacle before the point and gave `SV_DRIVE_STUCK`. Before the braking distance, the cars braked only inside the radius, slid out
of it and turned around. A hunt plugin that gives a bot car a street route to an NPC on foot and, within 40 units, follows the NPC with the helper
(wheel and throttle, 15 ticks of lead) ran over 20 of 20 NPCs that stood one lane beside the car and 19 of 22 on the sidewalk. With the route alone the
same test gave 12 of 24 and 1 of 10.

## Death counter (N60)

`human.despawn` appends an integer property with get and set, capability 10, version 1.
The range is 0 to 3600 ticks. The slot is zero.
Set requires a safe callback on the server thread and a ready world.
A human with health above -4 returns `SV_STATE`.
A stale, inactive or wrong-kind human reference returns `SV_NOT_FOUND`.
A bad range or slot returns `SV_INVALID`.
The host saves the first timer and binds cleanup to the human reference and world reset sequence.
The last plugin writer owns cleanup. Stop restores the timer if that same human still exists.
Cleanup never revives a body, recreates a body, or reverses a death tax.

Below 2700, the next dead-body tick releases the player through the normal game code.
The release clears both ownership links and applies the normal death rules.
At zero, normal simulation can remove the body. Rounds mode keeps a dead body for at least four ticks.
Health -4 is accepted, but normal simulation resets its timer to 3600 while it has a player.
A write before the first death tick can bypass the timer-based death notice.
This operation allocates no memory and needs no restart.
The original client was not tested. Client effect unknown.

## Street query (N27)

`street_near(owner, position, radius, out)` appends a read to capability 3, version 1.
It requires a host callback on the server thread and a ready world.
Each position axis must be finite and within -32768 to 32768.
The radius must be finite, above zero and at most 512 units.
The output size must cover `SvAiStreetPosition`.
The result copies one street point, position, direction vector and next node index.
It returns no pointer into the shared road graph and allocates no memory.

The search checks at most 512 roads, two directions and three lanes per direction.
Each lane has 17 samples, at eight-unit steps within 64 units of the projection.
Samples stay eight units beyond each intersection extent and follow the six-tile city ramp.
The result is a car position, 1.5 units above the street.
This bounded search can miss a free position between samples or farther along the same road.
A candidate needs 16 units from every active object center and four units from every active human center.
This is a bounded center-distance check. It does not reserve space or prove clearance for every vehicle shape.
No candidate returns `SV_NOT_FOUND`. Bad arguments return `SV_INVALID`.
A graph with a count out of range returns `SV_FAILED`. A road with bad endpoints, membership, geometry or a lane count above 3 is skipped, and the log names the first three skipped roads.
An invalid context returns `SV_STATE`.
Errors leave the output unchanged.
The query changes no game state, sends no packet and needs no restart.

## Possession (N45)

`possess(owner, player, bot, flags)` is a method of `SvGameAi`, capability 3. Version 2 of the table added the `flags` argument and the table refuses version 1.
A plugin that was built for version 1 must be built again. `flags` is 0 or `SV_POSSESS_KEEP_TEAM`. Any other bit returns `SV_INVALID`.
It gives a real player the body of a bot. It needs a safe callback on the server thread and a ready world.
A player that is a bot returns `SV_DENIED`. A stale or wrong-kind reference returns `SV_NOT_FOUND`.
Both bodies must be consistent and alive, on foot, with the player account and the teams in range. Any other state returns `SV_STATE`.
A second possession for the same player while one is active returns `SV_CONFLICT`.

The call swaps the body links of the two players. It sets the team of the new body to the team of the player, unless `SV_POSSESS_KEEP_TEAM` is set.
It rolls back before it publishes if a link does not hold, and it returns `SV_FAILED`.
The old body of the player stays in the world without an owner. The bot has no body after the call.
The host sends the update events for both players and both bodies.
The possession ends when the plugin stops or the world resets. The host then gives the bodies back if they still match.
`unpossess(owner, player)` ends a possession before that. It appends a method to `SvGameAi`, capability 3, version 1.
It needs a safe callback on the server thread. A stale or wrong-kind reference, or a player with no possession, returns `SV_NOT_FOUND`.
A possession that another plugin made returns `SV_DENIED`. A possession from before a round reset is gone, so it returns `SV_NOT_FOUND`.
The call uses the same release as the stop of the plugin. The bot gets its body back when the body has no owner.
The player gets the old body back when that body is alive and has no owner. The body the player left stays without an owner otherwise.
The host sends the update events for both players and both bodies.
The original client was not tested. The camera of the client follows the human of the update event. Client effect unknown.

**The account of the old body.** The game copies the account of a player to the human body when it makes the body. So the body of a live player can hold the account number, and `possess` does not refuse it. The call keeps that number and uses it when it gives the body back.
Only the body of the bot must have no account. If `possess` returns `SV_STATE`, the server writes the reason to its log.

**The team (`flags`).** With flags 0 the body of the bot takes the team of the player. With `SV_POSSESS_KEEP_TEAM` the body keeps the team of the bot.
The player then plays inside the team of the bot, for example to walk among its friends.
`unpossess` and the stop of the plugin put the body back in the team of the bot in both modes.

**The despawn timer.** A body with no player counts its despawn timer down from 3600. At 32 ticks each second the body would go after about two minutes.
While a possession lasts, the host sets the timer of the old body back to 3600 on each tick. A long possession does not lose the old body. The hold ends with the possession.

## Street map reads (N63)

`road(owner, index, out)` and `intersection(owner, index, out)` append two reads to `SvGameAi`, capability 3, version 1.
They require a host callback on the server thread and a ready world.
The output size must cover `SvAiRoad` or `SvAiIntersection`. A null or short output returns `SV_INVALID`.
Graph counts outside 0 to 512 roads or 0 to 1024 intersections return `SV_FAILED`.
An index from the count up returns `SV_NOT_FOUND`. An invalid context returns `SV_STATE`.
Errors leave the output unchanged.

A road copies its count, the two end intersections, the kind (0 along x, 1 along z), the lanes on each side,
the unit direction from the first end to the second and the unit side vector.
A street point with direction 0 runs from `ends[0]` to `ends[1]`.
An intersection copies its count, its position, the road at each of the four sides (-1 for none),
the extent of each road and the light of each side.
The light is the value that `logicsimulation` writes for the cars that arrive on that side: 0 green, 1 yellow, 2 red.
A car stops at 1 and 2 unless it is in chase mode. The light changes each tick, so the copy holds for the current tick.
The reads copy values only. They return no pointer into `sr_data_city`, change no game state and allocate no memory.
A plugin can walk the graph and build a closed `street_route` from A to B and back.

## Trigger count (N75)

`item.trigger_ticks` appends an integer property with get and set, capability 10, version 1.
The range is 0 to 3600 ticks. The slot is zero. `add` returns `SV_DENIED`.
Set requires a safe callback on the server thread and a ready world.
A stale, inactive or wrong-kind item reference returns `SV_NOT_FOUND`. A bad range or slot returns `SV_INVALID`.

`itemweaponsimulation` counts the ticks that the use bit of a held gun is down and fires when the count equals 2
(6 for the Magnum), with a round and no cooldown.
An automatic gun stops the count at that value and fires at each cooldown while the trigger stays down.
The 9 mm and the Magnum count on, so a held trigger fires once.
A write of 0 lets a held pistol fire again after 2 ticks (6 for the Magnum).
A write of 0 on each tick holds the fire of an automatic gun. A value above the need also holds it, because the count
then never equals the need.
When the use bit is up, the game sets the count to 0 on each tick. So the effect of a write ends at the next release
of the trigger, and stop has no value to restore. The host keeps no cleanup record for this row.
The original client was not tested for the gun of a real player. Client effect unknown.

## Aim snap (N77)

`aim_snap(owner, bot, enabled)` appends a policy method to `SvGameAi`, capability 3, version 1.
It accepts 0 or 1 for a bot with a consistent body, during a safe callback on the server thread, with a ready world.
A non-bot returns `SV_DENIED`. A stale or wrong-kind reference returns `SV_NOT_FOUND`.
A bad value returns `SV_INVALID`. A missing body or missing game hooks return `SV_STATE`.

With 1, `playerai` sets the yaw and pitch of the bot to its aim at the current threat in the same update,
on foot and as an armed passenger. Without the policy the game turns by 1/16 of the gap on each update,
and a bot fires only within 0.125 rad. The game still decides each shot: the threat level, the distance,
the friend and car body checks and the shot chance do not change.
The policy is part of the bot control lease. Release, plugin stop, slot reuse and world reset clear it.
The original client was not tested. Client effect unknown.

## Known limits

These limits come from the design, not from a defect. Each one has a row in the need list of [legacy modules](../legacy-modules.md).

- A driver route can be open (`street_route_open`), and `driver_speed` sets the base speed. A stop at a given point is still open (N64, the rest).
- Chase mode switches four effects together: a higher target speed, a larger lateral limit, a lane change and no stop at red lights (N65).
- The shot chance sets the hesitation to fire. `accuracy` sets the aim noise, and `sight_range` sets the range. Perception has no field of view (N68, the rest). `human.ai_friend` filters threats by human (N83).
- A possession has no reverse call (N66).
- Passenger aim takes a player as the target, in seats 1 to 3 (N61).
- Most writes return to the first value when the plugin stops. Things that a plugin creates, such as a possession, follow their own rule. Read each section.

## Owner decisions

- Is half-speed walking acceptable while a bot aims? The existing game uses that speed for mode 2.
- Does the requested death counter mean `despawn_timer`? The requirement remains probable until its author confirms it.
- For possession, should the old body stay ownerless or transfer to the bot? This brief selects the ownerless rule.
