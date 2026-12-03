/* The input lock of a real player (N71) and the input override of any player (N81). The client sends its input in each
 * packet. After the server has read the packets and the default AI has run, an override puts plugin values over the parts
 * that it chose, and then a lock puts the held values over what is left, so the body and the view stay still. */
#include "plugin_host.h"
#include "plugin_entities.h"
#include "sv_game_write.h"
#include "plugin_game_internal.h"
#include "player.h"
#include "server.h"
#include "sr_runtime.h"
#include "sr_server.h"
#include <math.h>
#include <string.h>

typedef struct {
    SvOwner owner;
    SvEntity player;
    uint64_t reset;
    uint32_t parts;
    float yaw, pitch, arm_axis, arm_pitch;
} Lock;

static Lock locks[SR_MAX_PLAYER];

static int lock_live(const Lock *lock, int32_t index)
{
    return lock->owner && lock->reset == sv_game_reset_sequence() &&
        sv_entity_resolve(SV_ENTITY_PLAYER, lock->player) == index;
}

SvResult SV_CALL sv_input_lock_set(SvOwner owner, SvEntity player, uint32_t parts)
{
    int32_t index;
    Lock *lock;
    Player *p;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    index = sv_entity_resolve(SV_ENTITY_PLAYER, player);
    if (index < 0)
        return SV_NOT_FOUND;
    if (parts > SV_INPUT_LOCK_ALL)
        return SV_INVALID;
    p = &sr_players[index];
    if (p->is_bot)
        return SV_DENIED;
    lock = &locks[index];
    if (lock_live(lock, index) && lock->owner != owner)
        return SV_CONFLICT;
    if (!parts) {
        if (lock_live(lock, index))
            memset(lock, 0, sizeof *lock);
        return SV_OK;
    }
    /* The view is held at the angles that the player has when the lock starts. */
    if (!lock_live(lock, index) || !(lock->parts & SV_INPUT_LOCK_VIEW)) {
        lock->yaw = p->yaw;
        lock->pitch = p->input_pitch;
        lock->arm_axis = p->input_extra[0];
        lock->arm_pitch = p->input_extra[1];
    }
    lock->owner = owner;
    lock->player = player;
    lock->reset = sv_game_reset_sequence();
    lock->parts = parts;
    return SV_OK;
}

void sv_input_lock_apply(void)
{
    int32_t i;
    for (i = 0; i < SR_MAX_PLAYER; ++i) {
        Lock *lock = &locks[i];
        Player *p = &sr_players[i];
        if (!lock->owner)
            continue;
        if (!lock_live(lock, i) || !p->active) {
            memset(lock, 0, sizeof *lock);
            continue;
        }
        if (lock->parts & SV_INPUT_LOCK_BODY) {
            memset(p->input_axes, 0, sizeof p->input_axes);
            p->input_buttons = 0;
        }
        if (lock->parts & SV_INPUT_LOCK_VIEW) {
            p->yaw = lock->yaw;
            p->input_pitch = lock->pitch;
            p->input_extra[0] = lock->arm_axis;
            p->input_extra[1] = lock->arm_pitch;
        }
    }
}

void sv_input_lock_release(SvOwner owner)
{
    int32_t i;
    for (i = 0; i < SR_MAX_PLAYER; ++i)
        if (locks[i].owner == owner)
            memset(&locks[i], 0, sizeof locks[i]);
}

/* ------------------------------------------------------------ input override (N81) */

typedef struct {
    SvOwner owner;
    SvEntity player, human, vehicle;
    uint64_t reset;
    int32_t seat;
    uint32_t parts, button_mask, ticks, flags;
    SvInputValues values;
    /* The last input of the client and the moves seen since the last write. */
    int has_client;
    float client_axes[4], client_yaw, client_pitch;
    uint32_t client_buttons, touched;
} Override;

/* What a plugin reads after its override ended. */
typedef struct {
    SvOwner owner;
    SvEntity player;
    uint32_t yielded, ended;
} OverrideEnd;

/* The parts that an ended override of a bot held. They go back to 0 before the next run of the default AI, because the AI
 * does not write every part: a driver with no route keeps the old steering and throttle. */
typedef struct {
    SvEntity player;
    uint32_t parts, button_mask;
} Neutral;

static Override overrides[SR_MAX_PLAYER];
static OverrideEnd ends[SR_MAX_PLAYER];
static Neutral neutral[SR_MAX_PLAYER];
static SvInputValues applied[SR_MAX_PLAYER];

static int finite_in(float value, float low, float high)
{
    return value == value && value - value == 0.0f && value >= low && value <= high;
}

/* 0 and the human index for a player with a living body, -1 otherwise. */
static int body_of(int32_t index, int32_t *human)
{
    int h = sr_players[index].human_id;
    if ((uint32_t)h >= SR_MAX_HUMAN || !sr_humans[h].active || sr_humans[h].player_id != index ||
        sr_humans[h].health <= 0)
        return -1;
    *human = h;
    return 0;
}

static SvEntity vehicle_of(int32_t human)
{
    int v = sr_humans[human].vehicle_id;
    return (uint32_t)v < SR_MAX_OBJECT ? sv_entity_at(SV_ENTITY_OBJECT, v) : 0;
}

static int override_live(const Override *o, int32_t index)
{
    return o->owner && o->reset == sv_game_reset_sequence() &&
        sv_entity_resolve(SV_ENTITY_PLAYER, o->player) == index && sr_players[index].active;
}

static void end_note(int32_t index)
{
    const Override *o = &overrides[index];
    OverrideEnd *e = &ends[index];
    if (e->owner != o->owner || e->player != o->player) {
        e->owner = o->owner;
        e->player = o->player;
        e->yielded = e->ended = 0;
    }
}

/* Marks the held parts of a bot for sv_input_before_ai. */
static void neutral_mark(int32_t index)
{
    const Override *o = &overrides[index];
    if (!sr_players[index].is_bot || !(o->parts & (SV_INPUT_ALL & ~SV_INPUT_VIEW)))
        return;
    if (neutral[index].player != o->player) {
        memset(&neutral[index], 0, sizeof neutral[index]);
        neutral[index].player = o->player;
    }
    neutral[index].parts |= o->parts & ~(uint32_t)SV_INPUT_VIEW;
    neutral[index].button_mask |= o->button_mask;
}

static void override_end(int32_t index, uint32_t reason)
{
    if (overrides[index].owner) {
        end_note(index);
        ends[index].ended = reason;
        neutral_mark(index);
    }
    memset(&overrides[index], 0, sizeof overrides[index]);
}

/* 1 when the body is still where the override started: the same human, alive, in the same vehicle and seat. */
static int override_place(const Override *o, int32_t index)
{
    int32_t human;
    if (body_of(index, &human) || sv_entity_at(SV_ENTITY_HUMAN, human) != o->human)
        return 0;
    if (vehicle_of(human) != o->vehicle)
        return 0;
    return !o->vehicle || sr_humans[human].vehicle_seat == o->seat;
}

static int values_valid(const SvInputValues *v)
{
    int j;
    if (!v || v->size < sizeof *v || v->buttons > SV_INPUT_BUTTONS_ALL ||
        !finite_in(v->yaw, -3.141593f, 3.141593f) || !finite_in(v->pitch, -1.570797f, 1.570797f) ||
        !finite_in(v->axes[0], -2.0f, 2.0f))
        return 0;
    for (j = 1; j < 4; ++j)
        if (!finite_in(v->axes[j], -1.0f, 1.0f))
            return 0;
    return 1;
}

SvResult SV_CALL sv_input_override_set(SvOwner owner, SvEntity player, const SvInputValues *values, uint32_t parts,
    uint32_t button_mask, uint32_t ticks, uint32_t flags)
{
    int32_t index, human;
    Override *o;
    int bot;
    if (!sv_plugins_write_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    index = sv_entity_resolve(SV_ENTITY_PLAYER, player);
    if (index < 0 || !sr_players[index].active)
        return SV_NOT_FOUND;
    bot = sr_players[index].is_bot != 0;
    /* A real player needs its own capability, apart from the bots of the ai capability. */
    if (!sv_plugins_has_capability(owner, bot ? SV_CAP_AI : SV_CAP_PLAYER_INPUT))
        return SV_DENIED;
    o = &overrides[index];
    if (override_live(o, index) && o->owner != owner)
        return SV_CONFLICT;
    if (!parts) {
        if (override_live(o, index))
            override_end(index, SV_INPUT_END_PLUGIN);
        return SV_OK;
    }
    if (parts > SV_INPUT_ALL || flags > SV_INPUT_YIELD_ALL || (bot && flags) ||
        ((parts & SV_INPUT_BUTTONS) && (!button_mask || button_mask > SV_INPUT_BUTTONS_ALL)) ||
        !ticks || ticks > (bot ? SV_INPUT_TICKS_MAX : SV_INPUT_PLAYER_TICKS_MAX) || !values_valid(values))
        return SV_INVALID;
    if (body_of(index, &human))
        return SV_STATE;
    if (!override_live(o, index) || o->human != sv_entity_at(SV_ENTITY_HUMAN, human) ||
        o->vehicle != vehicle_of(human) || (o->vehicle && o->seat != sr_humans[human].vehicle_seat)) {
        /* A new override starts with no client input seen. A renewal keeps what the client did. */
        memset(o, 0, sizeof *o);
        o->owner = owner;
        o->player = player;
        o->reset = sv_game_reset_sequence();
        o->human = sv_entity_at(SV_ENTITY_HUMAN, human);
        o->vehicle = vehicle_of(human);
        o->seat = o->vehicle ? sr_humans[human].vehicle_seat : -1;
    }
    o->parts = parts;
    o->button_mask = (parts & SV_INPUT_BUTTONS) ? button_mask : 0;
    o->ticks = ticks;
    o->flags = flags;
    o->values = *values;
    o->values.size = sizeof o->values;
    if (ends[index].owner == owner)
        memset(&ends[index], 0, sizeof ends[index]);
    return SV_OK;
}

SvResult SV_CALL sv_input_override_state(SvOwner owner, SvEntity player, SvInputOverrideState *out)
{
    int32_t index;
    SvInputOverrideState value;
    const Override *o;
    if (!sv_plugins_context(owner) || !sv_game_is_ready())
        return SV_STATE;
    index = sv_entity_resolve(SV_ENTITY_PLAYER, player);
    if (index < 0 || !sr_players[index].active)
        return SV_NOT_FOUND;
    if (!out || out->size < sizeof value)
        return SV_INVALID;
    memset(&value, 0, sizeof value);
    value.size = sizeof value;
    value.values.size = sizeof value.values;
    value.seat = -1;
    o = &overrides[index];
    if (override_live(o, index)) {
        value.owner = o->owner == owner ? SV_INPUT_OWNER_MINE : SV_INPUT_OWNER_OTHER;
        value.vehicle = o->vehicle;
        value.seat = o->seat;
        if (o->owner == owner) {
            value.parts = o->parts;
            value.button_mask = o->button_mask;
            value.ticks = o->ticks;
            value.flags = o->flags;
            value.values = o->values;
        }
    }
    if (ends[index].owner == owner && ends[index].player == player) {
        value.yielded = ends[index].yielded;
        value.ended = ends[index].ended;
    }
    value.applied = applied[index];
    value.applied.size = sizeof value.applied;
    memcpy(out, &value, sizeof value);
    return SV_OK;
}

static int angle_moved(float now, float before)
{
    double d = (double)now - before;
    while (d > 3.141592653589793)
        d -= 6.283185307179586;
    while (d < -3.141592653589793)
        d += 6.283185307179586;
    return fabs(d) > 0.02;
}

/* The packet code calls this right after it reads the input of a client into the player. It runs before the override is
 * written, so it sees what the player did. A yield override keeps the moves until the next write. */
void sv_input_client(int32_t index)
{
    Override *o;
    const Player *p;
    uint32_t touched = 0;
    if ((uint32_t)index >= SR_MAX_PLAYER)
        return;
    o = &overrides[index];
    p = &sr_players[index];
    if (!o->owner || !(o->flags & SV_INPUT_YIELD_ALL))
        return;
    if (fabs((double)p->input_axes[1]) > 0.1)
        touched |= SV_INPUT_AXIS_1;
    if (fabs((double)p->input_axes[3]) > 0.1)
        touched |= SV_INPUT_AXIS_3;
    if (o->has_client) {
        if (fabs((double)p->input_axes[0] - o->client_axes[0]) > 0.1)
            touched |= SV_INPUT_AXIS_0;
        if (fabs((double)p->input_axes[2] - o->client_axes[2]) > 0.1)
            touched |= SV_INPUT_AXIS_2;
        if (p->input_buttons & ~o->client_buttons & o->button_mask)
            touched |= SV_INPUT_BUTTONS;
        if (angle_moved(p->yaw, o->client_yaw) || fabs((double)p->input_pitch - o->client_pitch) > 0.02)
            touched |= SV_INPUT_VIEW;
    }
    memcpy(o->client_axes, p->input_axes, sizeof o->client_axes);
    o->client_buttons = p->input_buttons;
    o->client_yaw = p->yaw;
    o->client_pitch = p->input_pitch;
    o->has_client = 1;
    o->touched |= touched & o->parts;
}

/* Ends the parts that the player moved: all of them with SV_INPUT_YIELD, only the moved ones with SV_INPUT_YIELD_PART. */
static void yield(int32_t index)
{
    Override *o = &overrides[index];
    uint32_t moved = o->touched & o->parts;
    o->touched = 0;
    if (!moved)
        return;
    end_note(index);
    if (o->flags & SV_INPUT_YIELD_PART) {
        ends[index].yielded |= moved;
        o->parts &= ~moved;
        if (!(o->parts & SV_INPUT_BUTTONS))
            o->button_mask = 0;
    } else {
        ends[index].yielded |= o->parts;
        o->parts = 0;
    }
    if (!o->parts)
        override_end(index, SV_INPUT_END_YIELD);
}

void sv_input_override_apply(void)
{
    int32_t i;
    int j;
    for (i = 0; i < SR_MAX_PLAYER; ++i) {
        Override *o = &overrides[i];
        Player *p = &sr_players[i];
        if (!o->owner)
            continue;
        if (!override_live(o, i)) {
            /* The player left or the round reset: the player reference is gone, so nobody reads the end. */
            memset(o, 0, sizeof *o);
            continue;
        }
        if (!override_place(o, i)) {
            override_end(i, SV_INPUT_END_BODY);
            continue;
        }
        yield(i);
        if (!o->owner)
            continue;
        for (j = 0; j < 4; ++j)
            if (o->parts & ((uint32_t)SV_INPUT_AXIS_0 << j))
                p->input_axes[j] = o->values.axes[j];
        if (o->parts & SV_INPUT_BUTTONS)
            p->input_buttons = (p->input_buttons & ~o->button_mask) | (o->values.buttons & o->button_mask);
        if (o->parts & SV_INPUT_VIEW) {
            p->yaw = o->values.yaw;
            p->input_pitch = o->values.pitch;
        }
        if (!--o->ticks)
            override_end(i, SV_INPUT_END_TICKS);
    }
}

/* The overrides first, then the locks, then a copy of what the simulation will use. */
void sv_input_apply(void)
{
    int32_t i;
    sv_input_override_apply();
    sv_input_lock_apply();
    for (i = 0; i < SR_MAX_PLAYER; ++i) {
        const Player *p = &sr_players[i];
        SvInputValues *a = &applied[i];
        a->size = sizeof *a;
        a->buttons = p->input_buttons;
        memcpy(a->axes, p->input_axes, sizeof a->axes);
        a->yaw = p->yaw;
        a->pitch = p->input_pitch;
    }
}

/* The main loop calls this for a bot just before the default AI. */
void sv_input_before_ai(int32_t index)
{
    Neutral *n;
    int j;
    if ((uint32_t)index >= SR_MAX_PLAYER)
        return;
    n = &neutral[index];
    if (!n->parts)
        return;
    if (sv_entity_resolve(SV_ENTITY_PLAYER, n->player) == index && sr_players[index].is_bot) {
        Player *p = &sr_players[index];
        for (j = 0; j < 4; ++j)
            if (n->parts & ((uint32_t)SV_INPUT_AXIS_0 << j))
                p->input_axes[j] = 0.0f;
        p->input_buttons &= ~n->button_mask;
    }
    memset(n, 0, sizeof *n);
}

void sv_input_override_release(SvOwner owner)
{
    int32_t i;
    for (i = 0; i < SR_MAX_PLAYER; ++i) {
        if (overrides[i].owner == owner) {
            if (override_live(&overrides[i], i))
                neutral_mark(i);
            memset(&overrides[i], 0, sizeof overrides[i]);
        }
        if (ends[i].owner == owner)
            memset(&ends[i], 0, sizeof ends[i]);
    }
}
