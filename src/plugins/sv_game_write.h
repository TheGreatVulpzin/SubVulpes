#ifndef SV_GAME_WRITE_H
#define SV_GAME_WRITE_H

#include "sv_game.h"

#define SV_API_GAME_WRITE 2u
#define SV_GAME_WRITE_VERSION 1u
#define SV_BLOCK_EDIT_MAX 1024u
enum { SV_BLOCK_CLEAR = 0, SV_BLOCK_SOLID = 1 };

/* Message kinds: 0 is a server message for every client. Kind 4 reaches only admins, as the replies of the chat commands do. */
enum { SV_MESSAGE_SERVER = 0, SV_MESSAGE_ADMIN = 4 };
/* Sizes of the things that a plugin can make, as the game has them. */
enum { SV_LOOK_COUNT = 5, SV_ITEM_TYPE_COUNT = 27, SV_ITEM_SLOT_COUNT = 7, SV_OBJECT_TYPE_COUNT = 12,
    SV_OBJECT_COLOR_MAX = 5 };
/* The limits of a sound are a choice of this API. The game plays volumes from 0.5 to 1 and pitches from 0.5 to 1. */
#define SV_SOUND_VOLUME_MAX 2.0f
#define SV_SOUND_PITCH_MIN 0.1f
#define SV_SOUND_PITCH_MAX 4.0f
/* A teleport accepts finite coordinates inside this limit. */
#define SV_POSITION_LIMIT 32768.0f
/* The longest velocity of a bullet event: the fastest bullet of the game flies 15 units for each tick. */
#define SV_BULLET_SPEED_MAX 64.0f

#pragma pack(push, 8)
/* The values of an input_override: the buttons, the four axes and the view. The layout is the layout of SvAiInput. On foot,
 * axis 1 walks sideways and axis 3 walks forward. In the driver seat, axis 0 is the shifter (0 to 2: 2 with axis 2 above 0.5
 * is the reverse gear), axis 1 is the steering, axis 2 is the gear pedal (-1, 0 or 1) and axis 3 is the throttle (below 0
 * it brakes). yaw is -pi to pi and pitch is -pi/2 to pi/2. */
typedef struct {
    uint32_t size, buttons;
    float axes[4];
    float yaw, pitch;
} SvInputValues;

/* What input_override_state gives. owner is SV_INPUT_OWNER_NONE, SV_INPUT_OWNER_MINE or SV_INPUT_OWNER_OTHER. parts,
 * button_mask, ticks (the ticks that are left), flags and values are those of the override of this plugin, and 0 for the
 * override of another plugin. yielded is the mask of the parts that the player took back from this plugin with the yield
 * flags, and ended is the reason of the last end of an override of this plugin (SV_INPUT_END_). Both stay until the next
 * input_override of this plugin on the player. applied is the input that the simulation of the last tick used, after the
 * default AI, the override and the input lock. It needs the capability read, as SvGameRead.player does, and is 0 without
 * it. vehicle and seat are the place of the override: 0 and -1 on foot. */
typedef struct {
    uint32_t size, owner, parts, button_mask, ticks, flags, yielded, ended;
    SvInputValues values, applied;
    SvEntity vehicle;
    int32_t seat;
} SvInputOverrideState;

typedef struct {
    uint32_t size, version;
    /* Sends a text of 1 to 63 printable ASCII bytes to every client. */
    SvResult (SV_CALL *message)(SvOwner owner, uint32_t kind, const char *text);
    /* Adds the address of the player to the kick list and ends the connection. Bots have no connection. */
    SvResult (SV_CALL *kick)(SvOwner owner, SvEntity player);
    /* Adds money to an account and to each active player of it. The sum must fit in 32 bits. */
    SvResult (SV_CALL *add_money)(SvOwner owner, SvEntity account, int32_t amount);
    /* Moves a human on foot, a vehicle or a free item so that its place reaches the position: bone 0 of a human, the
     * center of a vehicle, the position of an item. The offset is the same for every part, and the speeds do not change.
     * SV_STATE for a human in a vehicle or an item that a human or another item holds. SV_DENIED for a piece of the train. */
    SvResult (SV_CALL *teleport)(SvOwner owner, SvEntity entity, SvVector position);
    /* Sets the five look selectors of a player and of its human, and sends the updates. */
    SvResult (SV_CALL *set_looks)(SvOwner owner, SvEntity player, const int32_t looks[SV_LOOK_COUNT]);
    /* Like message, but only the connection of this player gets the text. Other clients see an empty slot. */
    SvResult (SV_CALL *message_to)(SvOwner owner, uint32_t kind, SvEntity player, const char *text);
    /* Makes an item of a type from 0 to 26, except 26 (newspapers belong to the news system), at rest at the position.
     * The item reference goes to *item only on success. SV_LIMIT means that all item slots are in use. */
    SvResult (SV_CALL *item_create)(SvOwner owner, uint32_t type, SvVector position, SvEntity *item);
    /* Ends the life of an item. The game removes it in its next item lifetime pass. It leaves its human and its parent
     * item, and its children leave it. A key takes its vehicle with it. */
    SvResult (SV_CALL *item_remove)(SvOwner owner, SvEntity item);
    /* Puts an item in a slot of a human (0 and 1 hands, 2 to 6 pockets). SV_CONFLICT when the slot rules refuse it. */
    SvResult (SV_CALL *item_equip)(SvOwner owner, SvEntity item, SvEntity human, uint32_t slot);
    /* Puts a child item in a parent item, such as a magazine in a gun. The child must have no parent item.
     * SV_CONFLICT when the types do not fit or the parent is full. */
    SvResult (SV_CALL *item_attach)(SvOwner owner, SvEntity parent, SvEntity child);
    /* Takes an item out of its human or its parent item. SV_STATE when it has neither. */
    SvResult (SV_CALL *item_detach)(SvOwner owner, SvEntity item);
    /* Makes an object of a type from 0 to 11 (cars, trucks, the helicopter) at the position, turned by the yaw angle
     * in radians. The color is 0 to 5. Types 12 and 13 are the train pieces, which only the track system makes.
     * The reference goes to *object only on success. SV_LIMIT means that all 1,024 object slots are in use. */
    SvResult (SV_CALL *object_create)(SvOwner owner, uint32_t type, SvVector position, float yaw, int32_t color,
        SvEntity *object);
    /* Ends the life of an object. The game removes it in its next object lifetime pass, and the humans inside get out.
     * SV_DENIED for a train piece. */
    SvResult (SV_CALL *object_remove)(SvOwner owner, SvEntity object);
    /* Makes a bot player on foot in team 6 like the bots of the game, with a human at the position turned by the yaw angle.
     * The name is 0 to 31 printable ASCII bytes, or NULL for "NPC". The client shows the name above the body, and the very
     * first update event of the bot already carries it. The bot has no route and no end time. Both references go out only on
     * success. SV_LIMIT means that no player slot, human slot or bond is free, and then nothing is left behind. */
    SvResult (SV_CALL *npc_create)(SvOwner owner, SvVector position, float yaw, const char *name, SvEntity *player,
        SvEntity *human);
    /* Asks the game to remove a bot. Its bot expiry removes the human and the player in the next world logic pass.
     * SV_DENIED for a player who is not a bot. */
    SvResult (SV_CALL *npc_remove)(SvOwner owner, SvEntity player);
    /* Takes a human out of its vehicle as the exit button does, and moves a bone that the exit would put in a wall to the
     * near side of it. With stop 1 the speed of every bone becomes 0, so the body does not fly out at the speed of the
     * vehicle. SV_STATE when the human sits in no vehicle. stop must be 0 or 1. */
    SvResult (SV_CALL *vehicle_exit)(SvOwner owner, SvEntity human, int32_t stop);
    /* Plays a sound of the game at the position for the clients. The index must be below the size of the sound list of the
     * game (47). The volume is from 0 to SV_SOUND_VOLUME_MAX and the pitch from SV_SOUND_PITCH_MIN to SV_SOUND_PITCH_MAX. */
    SvResult (SV_CALL *sound)(SvOwner owner, uint32_t index, SvVector position, float volume, float pitch);
    /* Replaces news line "index", or adds a line when the index equals SvWorldState.headline_count, and sends it to the
     * clients. The text has 0 to SV_HEADLINE_TEXT_MAX printable ASCII characters. The game splits it at character 63 into
     * the two lines that the newspaper shows. SV_INVALID for a gap in the index or a bad text, SV_LIMIT when 1,024 lines
     * exist. The next round loads the news again, so a plugin that wants its line every round writes it again. */
    SvResult (SV_CALL *headline)(SvOwner owner, uint32_t index, const char *text);
    /* Seats a human on foot in a free seat of a vehicle (seat 0 is the driver), as the use button does for the nearest seat.
     * The seat must be below the seat count of the vehicle. SV_DENIED for a piece of the train, SV_INVALID for a bad seat,
     * SV_STATE for a human that is dead or already sits in a vehicle, SV_CONFLICT when the seat is taken. */
    SvResult (SV_CALL *vehicle_enter)(SvOwner owner, SvEntity human, SvEntity vehicle, int32_t seat);
    /* Gives a player, a bot included, a new name of 0 to 31 printable ASCII bytes, and sends the update to the clients. The
     * name of the account stays. Players who joined before may keep the old name on screen if their client reads it once. */
    SvResult (SV_CALL *set_name)(SvOwner owner, SvEntity player, const char *name);
    /* Makes a human say a text of 1 to 63 printable ASCII bytes, as the chat of a player does: the clients near the human
     * see it above the head. The range is 0 (short), 1 (normal) or 2 (long). SV_STATE for a human that is dead. */
    SvResult (SV_CALL *speak)(SvOwner owner, SvEntity human, const char *text, int32_t range);
    /* Tells the clients about a shot that the server does not simulate: a bullet of type 0 to 3 that starts at the position
     * with the velocity (units for each tick, at most SV_BULLET_SPEED_MAX long) and belongs to the weapon item. The clients
     * draw the tracer. No bullet exists in the server, so nothing is hit and no damage is made. The plugin makes the damage
     * itself (a line query and a health change), or it fires a real weapon. */
    SvResult (SV_CALL *bullet)(SvOwner owner, uint32_t type, SvVector position, SvVector velocity, SvEntity weapon);
    /* Tells the clients about the effect of a hit at the position: kind 0 a block of the level, 1 a human, 2 a vehicle and
     * 3 a drip of blood. The normal points out of the surface. It makes no damage. */
    SvResult (SV_CALL *bullet_hit)(SvOwner owner, uint32_t kind, SvVector position, SvVector normal);
    /* The host ends the items, vehicles and bots that a plugin made (item_create, object_create and npc_create) when that
     * plugin stops. This call gives one of them up, so it stays in the game after the stop. For a bot give the reference of
     * the player. SV_NOT_FOUND when this plugin did not make the thing, or when it is gone. */
    SvResult (SV_CALL *disown)(SvOwner owner, SvEntity entity);
    /* Requests one reset at the start of the next server tick. SV_STATE while a reset is pending. */
    SvResult (SV_CALL *world_reset)(SvOwner owner);
    /* Kick list access needs network. Addresses use the byte order of SvConnectionState.ip.
     * No method lists addresses. Malformed internal counts return SV_FAILED. */
    SvResult (SV_CALL *kicked_count)(SvOwner owner, uint32_t *count);
    SvResult (SV_CALL *kicked_remove)(SvOwner owner, const uint8_t address[4]);
    SvResult (SV_CALL *kicked_clear)(SvOwner owner);
    /* Safe callbacks only. Grid coordinates follow the read area table. Material is 0 to 1023 and must exist.
     * Only empty cells and normal cubes without interiors or city objects can change. Client effect unknown.
     * Writes restore when the plugin stops. Another owner of this cell or its neighbors gives SV_CONFLICT. */
    SvResult (SV_CALL *block_set)(SvOwner owner, uint32_t area, int32_t x, int32_t y, int32_t z,
        uint32_t value, uint32_t material);
    /* Ends the body of a real player, or a body that has no player. The body leaves its vehicle first. The items in its slots
     * leave them. The player stays and has no body, as after a death. No death tax runs. The body of a bot gives SV_DENIED:
     * use npc_remove. Safe callbacks only. SV_NOT_FOUND for a stale or wrong-kind reference. */
    SvResult (SV_CALL *human_remove)(SvOwner owner, SvEntity human);
    /* Holds the input of a real player. parts is a mix of SV_INPUT_LOCK_BODY (the movement axes and the buttons stay at 0,
     * so the body does not walk, jump or shoot) and SV_INPUT_LOCK_VIEW (the view stays at the angles of the moment of the
     * lock), or 0 to end the lock. The server puts the held values over the input of the client after it reads the packets.
     * Item and menu actions in the packet still run, because the server reads them first. The lock ends when the plugin
     * stops, the player leaves or the round resets. A bot gives SV_DENIED: use override_input. A lock of another plugin gives
     * SV_CONFLICT. SV_INVALID for a bit outside SV_INPUT_LOCK_ALL. Safe callbacks only. Client effect unknown: the client
     * predicts its own movement and may fight the server. */
    SvResult (SV_CALL *input_lock)(SvOwner owner, SvEntity player, uint32_t parts);
    /* Sets who hears whom. mode is SV_VOICE_DENY (the listener never hears the speaker), SV_VOICE_FORCE (the listener hears the
     * speaker at any distance, in one of its 8 voice slots) or SV_VOICE_DEFAULT (end the rule). The listener must be a real
     * player, and a bot gives SV_DENIED. A rule of another plugin for the same pair gives SV_CONFLICT. At most 256 rules exist
     * (SV_LIMIT). A rule ends when the plugin stops, when one of the two players leaves, or when the round resets. Radios are
     * not changed. Client effect unknown: the client may fade a voice by the distance that it knows. */
    SvResult (SV_CALL *voice_route)(SvOwner owner, SvEntity speaker, SvEntity listener, uint32_t mode);
    /* Sets the target speed of a locomotive (a train piece of type 12). The game uses 0.4. Any finite number from 0 up is valid, with no upper bound, and a high speed is not tested. A target of 0 brakes
     * the train anywhere, and the door face of the locomotive opens when the train stops, because the game moves the door with
     * the real speed. -1 gives the control back to the game. The bogies and every other object give SV_DENIED. A locomotive that
     * another plugin controls gives SV_CONFLICT, and 8 locomotives at most give SV_LIMIT. The setting ends when the plugin stops,
     * when the locomotive is gone, or when the round resets. Client effect unknown. */
    SvResult (SV_CALL *train_speed)(SvOwner owner, SvEntity locomotive, float throttle);
    /* Makes a train: a locomotive and two bogies. It stands on the track piece (an index from 0 up to the number of pieces) and
     * faces the station (SV_TRAIN_STATION_A or SV_TRAIN_STATION_B), which it then drives to. The game moves a locomotive
     * between these two stations. The call checks the room for the three objects, their particles and their bonds before it
     * starts, and gives SV_LIMIT when a piece would be missing. At most 8 locomotives exist (SV_LIMIT). SV_INVALID for a
     * station other than the two, for a piece outside the track, for a track with no stations, or for a null result
     * pointer. The train does not end with the plugin: end it with train_remove. A piece that is not a rail lets the train
     * fall. Client effect unknown: the client reads the object events, and it may not draw a train that it has not seen. */
    SvResult (SV_CALL *train_create)(SvOwner owner, uint32_t piece, uint32_t station, SvEntity *locomotive);
    /* Ends a locomotive and its two bogies in the same tick. SV_DENIED for a bogie and for every other object, because one
     * piece alone would leave a bond to a particle that is gone. SV_NOT_FOUND for an entity that is gone. */
    SvResult (SV_CALL *train_remove)(SvOwner owner, SvEntity locomotive);
    /* Plays a sound as a voice. file is the content of a WAV file: PCM of 8, 16, 24 or 32 bits or float of 32 or 64 bits, 1 to 8
     * channels, 1000 to 384000 Hz, at most 30 minutes and 64 MB. The server turns it into the voice format of the client (Speex
     * narrowband, 15 kbps, 20 ms for each frame) in a worker thread, and keeps the result in a cache of 8 sounds, so a sound that
     * plays again starts at once. The sound starts when the work is done. The host copies the file, so the plugin may free its own
     * copy. The source is a bot (the sound comes from its body) or an item (the sound comes from the item, so a plugin can put a
     * sound at any place by putting an item there). The host sends one frame every 20 ms. flags is 0 or SV_VOICE_LOOP. For an item,
     * range is the distance at which the sound is heard (0 gives 256, and any finite number from 0 up is valid, with no upper
     * bound), and listener is one real player that hears it, or 0 for every player. For a bot, range and listener must be 0: the bot
     * is heard by the normal distance rule and by voice_route. A second sound on the same source replaces the first one. Another
     * plugin's sound on the source gives SV_CONFLICT. 8 sounds at most play together (SV_LIMIT). A real player as the source gives
     * SV_DENIED. SV_NOT_FOUND for a source or listener that is gone. SV_INVALID for a file that is not a usable WAV file, or a bad
     * flag or range. SV_INCOMPATIBLE when this server was built without the Speex encoder (tools/voice/fetch_speex.ps1). The sound
     * ends when it is done, when voice_stop is called, when the plugin stops, when the source is gone or when the round resets.
     * Client effect unknown: nobody has played a sound of a plugin with the original client. */
    SvResult (SV_CALL *voice_play)(SvOwner owner, SvEntity source, const void *file, uint32_t size, uint32_t flags, float range,
        SvEntity listener);
    /* Ends the sound on a source. SV_OK also when no sound plays. SV_CONFLICT for the sound of another plugin. SV_NOT_FOUND for a
     * source that is gone. */
    SvResult (SV_CALL *voice_stop)(SvOwner owner, SvEntity source);
    /* Puts plugin values over the input of a player, for the parts in the mask SV_INPUT_: each axis alone, the buttons (only
     * the bits of button_mask) and the view. The other parts keep the input of the client or of the default AI. The server
     * writes the values after it reads the packets of the clients and after the default AI, just before the simulation, so
     * they win over the route, the chase and the overrides of the ai table. The input lock wins over them. The input mode
     * does not change. A bot needs the capability ai. A real player needs the capability player_input. The override lasts
     * ticks ticks: 1 to SV_INPUT_TICKS_MAX for a bot, 1 to SV_INPUT_PLAYER_TICKS_MAX for a real player. A plugin that wants
     * more calls again before the end. parts 0 ends the override of this plugin. flags is 0 for a bot. For a real player,
     * SV_INPUT_YIELD ends the override when the player moves a part of it, and SV_INPUT_YIELD_PART ends only the parts that
     * the player moved. The server reads the input of the client before it writes the override. A move is a change from the
     * input of the client when the override started (the last packet before it, or else the first packet after it): an axis
     * by more than 0.1 or the view by more than 0.02 rad. For the buttons of button_mask a move is a new press, so a button
     * that is down at the start does not count. A renewal keeps the start input, but it clears yielded and takes back the
     * parts: a plugin that respects the player reads yielded and stops renewing. The override ends when the plugin stops,
     * the player leaves, the round resets, the body dies (health 0 or less) or the body changes its seat or vehicle, or
     * leaves or enters a vehicle. The release of the ai table does not end it. When the override of a bot ends, its axes and
     * buttons go back to 0 before the next run of the default AI, which then writes what it drives. When the override of a
     * real player ends, the parts that it held get the last input of the client back, unless a packet came in that tick.
     * An override of another plugin on
     * the player gives SV_CONFLICT. SV_STATE for a player with no body. SV_DENIED without the capability. SV_INVALID for a
     * bit outside SV_INPUT_ALL or SV_INPUT_YIELD_ALL, a flag on a bot, button_mask 0 with SV_INPUT_BUTTONS, a button bit
     * outside SV_INPUT_BUTTONS_ALL, ticks out of range, or a value out of range: axis 0 is -2 to 2, axes 1 to 3 are -1 to
     * 1. Safe callbacks only. Client effect unknown: the client predicts the movement of its own body and car. */
    SvResult (SV_CALL *input_override)(SvOwner owner, SvEntity player, const SvInputValues *values, uint32_t parts,
        uint32_t button_mask, uint32_t ticks, uint32_t flags);
    /* The override on a player and the input that the simulation used. Any plugin with the write table can read the owner
     * and its own override; applied needs the capability read. SV_NOT_FOUND for a player that is gone. SV_INVALID for a
     * short out. */
    SvResult (SV_CALL *input_override_state)(SvOwner owner, SvEntity player, SvInputOverrideState *out);
} SvGameWrite;
#pragma pack(pop)

enum { SV_INPUT_LOCK_BODY = 1, SV_INPUT_LOCK_VIEW = 2, SV_INPUT_LOCK_ALL = 3 };
/* The parts of input_override. */
enum { SV_INPUT_AXIS_0 = 1, SV_INPUT_AXIS_1 = 2, SV_INPUT_AXIS_2 = 4, SV_INPUT_AXIS_3 = 8, SV_INPUT_BUTTONS = 16,
    SV_INPUT_VIEW = 32, SV_INPUT_ALL = 63 };
/* The flags of input_override. YIELD_PART ends only the parts that the player moves. */
enum { SV_INPUT_YIELD = 1, SV_INPUT_YIELD_PART = 2, SV_INPUT_YIELD_ALL = 3 };
enum { SV_INPUT_OWNER_NONE = 0, SV_INPUT_OWNER_MINE = 1, SV_INPUT_OWNER_OTHER = 2 };
/* Why an override ended: the time, a move of the player, the body (death, a seat or vehicle change, or no body), or the
 * plugin itself (parts 0). */
enum { SV_INPUT_END_NONE = 0, SV_INPUT_END_TICKS = 1, SV_INPUT_END_YIELD = 2, SV_INPUT_END_BODY = 3,
    SV_INPUT_END_PLUGIN = 4 };
#define SV_INPUT_TICKS_MAX 3600u
/* A fixed limit of the core for a real player: 10 seconds, so a plugin must renew the override. */
#define SV_INPUT_PLAYER_TICKS_MAX 600u
#define SV_INPUT_BUTTONS_ALL 0x7ffffu
enum { SV_VOICE_DEFAULT = 0, SV_VOICE_DENY = 1, SV_VOICE_FORCE = 2 };
enum { SV_VOICE_LOOP = 1 };
enum { SV_TRAIN_STATION_A = 0, SV_TRAIN_STATION_B = 1 };

/* The core side of input_lock. The main loop calls sv_input_lock_apply after it reads the packets. */
SvResult SV_CALL sv_input_lock_set(SvOwner owner, SvEntity player, uint32_t parts);
void sv_input_lock_apply(void);
void sv_input_lock_release(SvOwner owner);
/* The core side of input_override. The packet code calls sv_input_client after it reads the input of a client. The main loop
 * calls sv_input_apply after it reads the packets: it writes the overrides, then the locks, and keeps the applied input. */
SvResult SV_CALL sv_input_override_set(SvOwner owner, SvEntity player, const SvInputValues *values, uint32_t parts,
    uint32_t button_mask, uint32_t ticks, uint32_t flags);
SvResult SV_CALL sv_input_override_state(SvOwner owner, SvEntity player, SvInputOverrideState *out);
void sv_input_client(int32_t player);
void sv_input_override_apply(void);
void sv_input_apply(void);
void sv_input_override_release(SvOwner owner);
/* The main loop calls this for each bot before the default AI: an ended override gives the parts that it held back as 0. */
void sv_input_before_ai(int32_t player);
SvResult SV_CALL sv_voice_route(SvOwner owner, SvEntity speaker, SvEntity listener, uint32_t mode);
int sv_voice_mode(int speaker, int listener);
void sv_voice_release(SvOwner owner);
SvResult SV_CALL sv_train_speed(SvOwner owner, SvEntity locomotive, float throttle);
SvResult SV_CALL sv_train_create(SvOwner owner, uint32_t piece, uint32_t station, SvEntity *locomotive);
SvResult SV_CALL sv_train_remove(SvOwner owner, SvEntity locomotive);
SvResult SV_CALL sv_voice_play(SvOwner owner, SvEntity source, const void *file, uint32_t size, uint32_t flags, float range,
    SvEntity listener);
SvResult SV_CALL sv_voice_stop(SvOwner owner, SvEntity source);

/* The sound player. sv_voice_tick runs once for each server tick. The emitter calls give the voice code the clips that play from
 * an item: e is 0 to 7, the item is -1 when the emitter is free, and the ring holds its frames. */
void sv_voice_tick(void);
int sv_voice_busy(SvEntity source);
int sv_voice_emitter_item(int e);
float sv_voice_emitter_range(int e);
int sv_voice_emitter_hears(int e, int player);
const void *sv_voice_emitter_ring(int e);

#endif
