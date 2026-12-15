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
    /* The input of the client when the override started: a move is a change from it. A renewal keeps it. */
    int has_base;
    float base_axes[4], base_yaw, base_pitch;
    uint32_t last_buttons, touched;
} Override;

/* What a plugin reads after its override ended. */
typedef struct {
    SvOwner owner;
    SvEntity player;
    uint32_t yielded, ended;
} OverrideEnd;

/* The last input that each client sent. fresh is 1 when a packet came in during this tick. */
typedef struct {
    SvEntity player;
    int has, fresh;
    float axes[4], yaw, pitch;
    uint32_t buttons;
} Client;

/* The parts that an ended override held. A bot gets them back as 0 before the next run of the default AI, because the AI
 * does not write every part: a driver with no route would keep the old steering and throttle. A real player gets the last
 * input of its client back, because a late packet would leave the plugin values in place. due is the apply pass from which
 * the input of a real player comes back. */
typedef struct {
    SvEntity player;
    uint32_t parts, button_mask, due;
} Release;

static Override overrides[SR_MAX_PLAYER];
static OverrideEnd ends[SR_MAX_PLAYER];
static Client clients[SR_MAX_PLAYER];
static Release releases[SR_MAX_PLAYER];
static SvInputValues applied[SR_MAX_PLAYER];
static uint32_t apply_pass;

static int finite_in(float value, float low, float high)
{
    return value == value && value - value == 0.0f && value >= low && value <= high;
}

/* 0 and the human index for a player with a living body, -1 otherwise. */
static int body_of(int32_t index, int32_t *human)
{
    int h = sr_players[index].human_id;
    if ((uint32_t)h >= SR_HUMAN_CAPACITY || !sr_humans[h].active || sr_humans[h].player_id != index ||
        sr_humans[h].health <= 0)
        return -1;
    *human = h;
    return 0;
}

static SvEntity vehicle_of(int32_t human)
{
    int v = sr_humans[human].vehicle_id;
    return (uint32_t)v < SR_OBJECT_CAPACITY ? sv_entity_at(SV_ENTITY_OBJECT, v) : 0;
}

static int override_live(const Override *o, int32_t index)
{
    return o->owner && o->reset == sv_game_reset_sequence() &&
        sv_entity_resolve(SV_ENTITY_PLAYER, o->player) == index && sr_players[index].active;
}

static int client_of(int32_t index, SvEntity player)
{
    return clients[index].has && clients[index].player == player;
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

/* Marks the parts that the override held, for sv_input_before_ai (a bot) or release_input (a real player). */
static void release_mark(int32_t index, uint32_t due)
{
    const Override *o = &overrides[index];
    Release *r = &releases[index];
    uint32_t parts = o->parts;
    if (sr_players[index].is_bot)
        parts &= ~(uint32_t)SV_INPUT_VIEW;
    if (!parts)
        return;
    if (r->player != o->player) {
        memset(r, 0, sizeof *r);
        r->player = o->player;
    }
    r->parts |= parts;
    r->button_mask |= o->button_mask;
    r->due = due;
}

static void override_end(int32_t index, uint32_t reason, uint32_t due)
{
    if (overrides[index].owner) {
        end_note(index);
        ends[index].ended = reason;
        release_mark(index, due);
    }
    memset(&overrides[index], 0, sizeof overrides[index]);
}

/* Gives a real player the last input of its client for the parts that an ended override held. A packet in this tick
 * already put the input of the client in place. A new override on the player writes its own values. */
static void release_input(void)
{
    int32_t i;
    int j;
    for (i = 0; i < SR_MAX_PLAYER; ++i) {
        Release *r = &releases[i];
        Player *p = &sr_players[i];
        const Client *c = &clients[i];
        if (!r->parts || p->is_bot || r->due > apply_pass)
            continue;
        if (sv_entity_resolve(SV_ENTITY_PLAYER, r->player) == i && !override_live(&overrides[i], i) &&
            !c->fresh && client_of(i, r->player)) {
            for (j = 0; j < 4; ++j)
                if (r->parts & ((uint32_t)SV_INPUT_AXIS_0 << j))
                    p->input_axes[j] = c->axes[j];
            if (r->parts & SV_INPUT_BUTTONS)
                p->input_buttons = (p->input_buttons & ~r->button_mask) | (c->buttons & r->button_mask);
            if (r->parts & SV_INPUT_VIEW) {
                p->yaw = c->yaw;
                p->input_pitch = c->pitch;
            }
        }
        memset(r, 0, sizeof *r);
    }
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

/* The input of the client when the override starts: the last packet before it, or else the first packet after it. */
static void base_from(Override *o, const float axes[4], float yaw, float pitch, uint32_t buttons)
{
    memcpy(o->base_axes, axes, sizeof o->base_axes);
    o->base_yaw = yaw;
    o->base_pitch = pitch;
    o->last_buttons = buttons;
    o->has_base = 1;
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
        /* The plugin calls this before the packets and the apply pass of this tick. */
        if (override_live(o, index))
            override_end(index, SV_INPUT_END_PLUGIN, apply_pass + 1u);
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
        /* A new override. A renewal keeps the start input and what the client did. */
        memset(o, 0, sizeof *o);
        o->owner = owner;
        o->player = player;
        o->reset = sv_game_reset_sequence();
        o->human = sv_entity_at(SV_ENTITY_HUMAN, human);
        o->vehicle = vehicle_of(human);
        o->seat = o->vehicle ? sr_humans[human].vehicle_seat : -1;
        if (!bot && client_of(index, player))
            base_from(o, clients[index].axes, clients[index].yaw, clients[index].pitch, clients[index].buttons);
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
    value.applied.size = sizeof value.applied;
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
    /* The applied input is the input of the player. SvGameRead.player gives the same fields only with read. */
    if (sv_plugins_has_capability(owner, SV_CAP_READ)) {
        value.applied = applied[index];
        value.applied.size = sizeof value.applied;
    }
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

/* The packet code calls this right after it reads the input of a client into the player, before any override is written.
 * It keeps the input of the client, and for a yield override it notes the parts that moved away from the start input.
 * A button counts when it is pressed anew, so a button that is down at the start does not count. */
void sv_input_client(int32_t index)
{
    Override *o;
    Client *c;
    const Player *p;
    uint32_t touched = 0;
    int j;
    if ((uint32_t)index >= SR_MAX_PLAYER)
        return;
    p = &sr_players[index];
    c = &clients[index];
    c->player = sv_entity_at(SV_ENTITY_PLAYER, index);
    memcpy(c->axes, p->input_axes, sizeof c->axes);
    c->buttons = p->input_buttons;
    c->yaw = p->yaw;
    c->pitch = p->input_pitch;
    c->has = c->fresh = 1;
    o = &overrides[index];
    if (!o->owner || !(o->flags & SV_INPUT_YIELD_ALL))
        return;
    if (!o->has_base) {
        base_from(o, p->input_axes, p->yaw, p->input_pitch, p->input_buttons);
        return;
    }
    for (j = 0; j < 4; ++j)
        if (fabs((double)p->input_axes[j] - o->base_axes[j]) > 0.1)
            touched |= (uint32_t)SV_INPUT_AXIS_0 << j;
    if (p->input_buttons & ~o->last_buttons & o->button_mask)
        touched |= SV_INPUT_BUTTONS;
    if (angle_moved(p->yaw, o->base_yaw) || fabs((double)p->input_pitch - o->base_pitch) > 0.02)
        touched |= SV_INPUT_VIEW;
    o->last_buttons = p->input_buttons;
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
    }
    if (!(o->flags & SV_INPUT_YIELD_PART) || !o->parts)
        override_end(index, SV_INPUT_END_YIELD, apply_pass);
}

void sv_input_override_apply(void)
{
    int32_t i;
    int j;
    ++apply_pass;
    /* Ends from the plugin callbacks of this tick and from the time limit of the last pass. */
    release_input();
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
            override_end(i, SV_INPUT_END_BODY, apply_pass);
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
        /* The last write of the time limit stays for this tick. The input comes back in the next pass. */
        if (!--o->ticks)
            override_end(i, SV_INPUT_END_TICKS, apply_pass + 1u);
    }
    /* Ends of this pass: a moved part or a body change. */
    release_input();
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
        clients[i].fresh = 0;
    }
}

/* The main loop calls this for a bot just before the default AI. */
void sv_input_before_ai(int32_t index)
{
    Release *r;
    int j;
    if ((uint32_t)index >= SR_MAX_PLAYER)
        return;
    r = &releases[index];
    if (!r->parts || !sr_players[index].is_bot)
        return;
    if (sv_entity_resolve(SV_ENTITY_PLAYER, r->player) == index) {
        Player *p = &sr_players[index];
        for (j = 0; j < 4; ++j)
            if (r->parts & ((uint32_t)SV_INPUT_AXIS_0 << j))
                p->input_axes[j] = 0.0f;
        p->input_buttons &= ~r->button_mask;
    }
    memset(r, 0, sizeof *r);
}

void sv_input_override_release(SvOwner owner)
{
    int32_t i;
    for (i = 0; i < SR_MAX_PLAYER; ++i) {
        if (overrides[i].owner == owner) {
            if (override_live(&overrides[i], i))
                release_mark(i, apply_pass + 1u);
            memset(&overrides[i], 0, sizeof overrides[i]);
        }
        if (ends[i].owner == owner)
            memset(&ends[i], 0, sizeof ends[i]);
    }
}
