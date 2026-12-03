#ifndef SV_DRIVE_H
#define SV_DRIVE_H

/* Drive helper of the SDK (N81). It is plugin code, not a table of the host: the functions below compile into the plugin
 * that includes this header, and they only call SvGameRead and SvGameWrite.input_override. A fix here needs a rebuild of
 * the plugin, not of the server.
 *
 * A plugin calls sv_drive_point or sv_drive_follow once in each tick for each car that it steers. Each call reads the car,
 * turns the wheel toward the point with the steering law of the default car AI, and renews the override for a few ticks
 * (the lease), so a missed tick does not give the wheel back. The call says how the drive goes: active, arrived, stuck,
 * lost, yielded or an error. The limits of these states are settings of the plugin. sv_drive_stop gives the wheel back.
 *
 * The flags:
 * - SV_DRIVE_OFFROAD: the helper also holds the throttle (config.throttle), so the car leaves the lanes. Without it the
 *   throttle stays with the default AI and its route: the car keeps the speed of the traffic and stops at red lights.
 *   A bot with no route needs it, because its AI writes no throttle.
 * - SV_DRIVE_STOP_AT: at the point the helper brakes and holds the car still. It also holds the throttle.
 * - SV_DRIVE_KEEP_ROUTE: when the drive arrives, gets stuck or loses its target, the helper gives the wheel back at once,
 *   so the route of the AI takes the car again.
 * - SV_DRIVE_YIELD: for a real player at the wheel, the override ends when the player steers (SV_INPUT_YIELD). The flag
 *   is ignored for a bot. Driving a real player needs the capability player_input.
 *
 * The plugin needs the capabilities read (the car, and the applied input of input_override_state) and write, plus ai for
 * a bot at the wheel. */

#include <math.h>
#include <stddef.h>
#include <string.h>
#include "sv_game_read.h"
#include "sv_game_write.h"

#if defined(_MSC_VER)
#define SV_DRIVE_FN static __inline
#else
#define SV_DRIVE_FN static inline
#endif

enum { SV_DRIVE_OFFROAD = 1, SV_DRIVE_STOP_AT = 2, SV_DRIVE_KEEP_ROUTE = 4, SV_DRIVE_YIELD = 8 };
enum { SV_DRIVE_IDLE, SV_DRIVE_ACTIVE, SV_DRIVE_ARRIVED, SV_DRIVE_STUCK, SV_DRIVE_LOST, SV_DRIVE_YIELDED, SV_DRIVE_ERROR };

typedef struct {
    uint32_t flags;
    uint32_t lease;       /* ticks of each renewal, 2 to 60. Default 4: one missed tick keeps the wheel. */
    uint32_t stuck_ticks; /* ticks below stuck_speed with throttle before SV_DRIVE_STUCK. Default 120. */
    float throttle;       /* throttle with SV_DRIVE_OFFROAD, -1 to 1. Default 1. */
    float arrive_radius;  /* SV_DRIVE_ARRIVED at this flat distance or less. Default 4 units. */
    float stuck_speed;    /* units per tick. Default 0.03. */
    float lead_ticks;     /* sv_drive_follow aims where the target will be after this many ticks. Default 0. */
} SvDriveConfig;

typedef struct {
    const SvGameRead *read;
    const SvGameWrite *write;
    SvOwner owner;
    SvEntity driver;      /* the player at the wheel */
    SvDriveConfig config;
    int status;           /* the last SV_DRIVE_ state */
    SvResult result;      /* the last API result: the cause of SV_DRIVE_ERROR */
    float distance;       /* flat distance from the car to the point of the last call */
    float steer;          /* the wheel of the last call, -1 to 1 */
    uint32_t still;       /* ticks without speed while the car should move */
    int holding;          /* 1 while the helper holds an override */
} SvDrive;

SV_DRIVE_FN void sv_drive_defaults(SvDriveConfig *config)
{
    memset(config, 0, sizeof *config);
    config->lease = 4;
    config->stuck_ticks = 120;
    config->throttle = 1.0f;
    config->arrive_radius = 4.0f;
    config->stuck_speed = 0.03f;
}

/* 1 when the server has input_override (N81). Without it, every call gives SV_DRIVE_ERROR with SV_INCOMPATIBLE. */
SV_DRIVE_FN int sv_drive_available(const SvGameWrite *write)
{
    return write && write->size >= offsetof(SvGameWrite, input_override_state) + sizeof write->input_override_state;
}

/* config may be NULL for the defaults. */
SV_DRIVE_FN void sv_drive_init(SvDrive *drive, const SvGameRead *read, const SvGameWrite *write, SvOwner owner,
    SvEntity driver, const SvDriveConfig *config)
{
    memset(drive, 0, sizeof *drive);
    drive->read = read;
    drive->write = write;
    drive->owner = owner;
    drive->driver = driver;
    if (config)
        drive->config = *config;
    else
        sv_drive_defaults(&drive->config);
    if (drive->config.lease < 2)
        drive->config.lease = 2;
    if (drive->config.lease > 60)
        drive->config.lease = 60;
}

/* The steering law of the default car AI (ai_playercar): the side of the direction to the point in the frame of the car.
 * The nose of a car points along -rotation[2]. A point within 45 degrees of the tail gives full lock, so the car turns
 * around. *ahead gets the cosine of the angle between the nose and the point: 1 straight ahead, -1 straight behind. */
SV_DRIVE_FN float sv_drive_steer(const SvObjectState *car, SvVector point, float *ahead)
{
    const SvVector *r1 = &car->rotation[1], *r2 = &car->rotation[2];
    float vx = point.x - car->position.x, vy = point.y - car->position.y, vz = point.z - car->position.z;
    float length = sqrtf(vx * vx + vy * vy + vz * vz), cx, cy, cz, steer, back;
    if (length <= 0.0f) {
        if (ahead)
            *ahead = 1.0f;
        return 0.0f;
    }
    vx /= length;
    vy /= length;
    vz /= length;
    cx = r2->y * vz - vy * r2->z;
    cy = vx * r2->z - vz * r2->x;
    cz = vy * r2->x - r2->y * vx;
    steer = r1->x * cx + r1->y * cy + r1->z * cz;
    back = vx * r2->x + vy * r2->y + vz * r2->z;
    if (ahead)
        *ahead = -back;
    if (back > 0.707f)
        return steer < 0.0f ? -1.0f : 1.0f;
    return steer < -1.0f ? -1.0f : steer > 1.0f ? 1.0f : steer;
}

/* Reads the car of the driver: the driver must sit in seat 0 of a vehicle. */
SV_DRIVE_FN SvResult sv_drive_car(const SvDrive *drive, SvPlayerState *player, SvObjectState *car)
{
    SvHumanState body;
    SvResult r;
    memset(player, 0, sizeof *player);
    player->size = sizeof *player;
    memset(&body, 0, sizeof body);
    body.size = sizeof body;
    memset(car, 0, sizeof *car);
    car->size = sizeof *car;
    if ((r = drive->read->player(drive->owner, drive->driver, player)) != SV_OK)
        return r;
    if (!player->human || (r = drive->read->human(drive->owner, player->human, &body)) != SV_OK)
        return player->human ? r : SV_STATE;
    if (!body.vehicle || body.seat != 0 || body.health <= 0)
        return SV_STATE;
    return drive->read->object(drive->owner, body.vehicle, car);
}

/* Gives the wheel back. Safe to call when the helper holds nothing. */
SV_DRIVE_FN void sv_drive_stop(SvDrive *drive)
{
    SvInputValues none;
    if (drive->holding && sv_drive_available(drive->write)) {
        memset(&none, 0, sizeof none);
        none.size = sizeof none;
        drive->write->input_override(drive->owner, drive->driver, &none, 0, 0, 0, 0);
    }
    drive->holding = 0;
}

SV_DRIVE_FN int sv_drive_error(SvDrive *drive, SvResult result)
{
    drive->result = result;
    drive->status = SV_DRIVE_ERROR;
    return drive->status;
}

/* Ends the drive in a final state. With SV_DRIVE_KEEP_ROUTE the wheel goes back at once. */
SV_DRIVE_FN int sv_drive_final(SvDrive *drive, int status)
{
    if (drive->config.flags & SV_DRIVE_KEEP_ROUTE)
        sv_drive_stop(drive);
    drive->status = status;
    return status;
}

/* One tick of a drive to a point. Call it once in each tick. */
SV_DRIVE_FN int sv_drive_point(SvDrive *drive, SvVector point)
{
    SvPlayerState player;
    SvObjectState car;
    SvInputOverrideState state;
    SvInputValues values;
    uint32_t parts = SV_INPUT_AXIS_1, flags = 0;
    float dx, dz, speed, ahead;
    int arrived, moving;
    SvResult r;
    drive->result = SV_OK;
    if (!sv_drive_available(drive->write))
        return sv_drive_error(drive, SV_INCOMPATIBLE);
    if (drive->status == SV_DRIVE_YIELDED)
        return drive->status;
    if ((r = sv_drive_car(drive, &player, &car)) != SV_OK) {
        drive->holding = 0;
        return sv_drive_error(drive, r);
    }
    /* A real player who took the wheel back keeps it until the plugin starts a new drive with sv_drive_init. */
    memset(&state, 0, sizeof state);
    state.size = sizeof state;
    if (drive->holding && drive->write->input_override_state(drive->owner, drive->driver, &state) == SV_OK &&
        state.owner == SV_INPUT_OWNER_NONE && state.ended == SV_INPUT_END_YIELD) {
        drive->holding = 0;
        drive->status = SV_DRIVE_YIELDED;
        return drive->status;
    }
    dx = point.x - car.position.x;
    dz = point.z - car.position.z;
    drive->distance = sqrtf(dx * dx + dz * dz);
    speed = sqrtf(car.velocity.x * car.velocity.x + car.velocity.z * car.velocity.z);
    arrived = drive->distance <= drive->config.arrive_radius;
    /* Without STOP_AT the helper stops steering at the point. The lease runs out, unless KEEP_ROUTE ends it at once. */
    if (arrived && !(drive->config.flags & SV_DRIVE_STOP_AT))
        return sv_drive_final(drive, SV_DRIVE_ARRIVED);
    memset(&values, 0, sizeof values);
    values.size = sizeof values;
    drive->steer = arrived ? 0.0f : sv_drive_steer(&car, point, &ahead);
    values.axes[1] = drive->steer;
    if (drive->config.flags & (SV_DRIVE_OFFROAD | SV_DRIVE_STOP_AT)) {
        parts |= SV_INPUT_AXIS_3;
        values.axes[3] = arrived ? -1.0f : drive->config.throttle;
    }
    if ((drive->config.flags & SV_DRIVE_YIELD) && !player.is_bot)
        flags = SV_INPUT_YIELD;
    r = drive->write->input_override(drive->owner, drive->driver, &values, parts, 0, drive->config.lease, flags);
    if (r != SV_OK) {
        drive->holding = 0;
        return sv_drive_error(drive, r);
    }
    drive->holding = 1;
    if (arrived) {
        drive->still = 0;
        drive->status = SV_DRIVE_ARRIVED;
        return drive->status;
    }
    /* Stuck: the car should move (the helper or the AI gives throttle) but it does not. */
    moving = (parts & SV_INPUT_AXIS_3) ? values.axes[3] > 0.1f : state.applied.axes[3] > 0.1f;
    if (moving && speed < drive->config.stuck_speed)
        ++drive->still;
    else
        drive->still = 0;
    if (drive->config.stuck_ticks && drive->still >= drive->config.stuck_ticks)
        return sv_drive_final(drive, SV_DRIVE_STUCK);
    drive->status = SV_DRIVE_ACTIVE;
    return drive->status;
}

/* One tick of a drive after a target: a player (the helper follows its body), a human (on foot or in a car) or an object.
 * The helper aims where the target will be after config.lead_ticks ticks. A target that is gone, a player with no body,
 * or a human with no health gives SV_DRIVE_LOST. */
SV_DRIVE_FN int sv_drive_follow(SvDrive *drive, SvEntity target)
{
    SvVector point, velocity;
    SvPlayerState player;
    SvHumanState human;
    SvObjectState object;
    memset(&player, 0, sizeof player);
    player.size = sizeof player;
    memset(&human, 0, sizeof human);
    human.size = sizeof human;
    memset(&object, 0, sizeof object);
    object.size = sizeof object;
    if (!sv_drive_available(drive->write))
        return sv_drive_error(drive, SV_INCOMPATIBLE);
    if (drive->read->player(drive->owner, target, &player) == SV_OK) {
        if (!player.human)
            return sv_drive_final(drive, SV_DRIVE_LOST);
        target = player.human;
    }
    if (drive->read->human(drive->owner, target, &human) == SV_OK) {
        if (human.health <= 0)
            return sv_drive_final(drive, SV_DRIVE_LOST);
        point = human.position;
        velocity = human.velocity;
    } else if (drive->read->object(drive->owner, target, &object) == SV_OK) {
        point = object.position;
        velocity = object.velocity;
    } else {
        return sv_drive_final(drive, SV_DRIVE_LOST);
    }
    point.x += velocity.x * drive->config.lead_ticks;
    point.z += velocity.z * drive->config.lead_ticks;
    return sv_drive_point(drive, point);
}

#endif
