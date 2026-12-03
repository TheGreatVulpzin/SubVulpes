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
 * The helper holds the wheel (axis 1) and, with OFFROAD or STOP_AT, the throttle (axis 3). It never holds the shifter or
 * the gear pedal, so it does not back a stuck car out: a plugin that wants that calls input_override itself (axis 0 at 2,
 * axis 2 at 1 and a throttle above 0 give the reverse gear).
 *
 * The flags:
 * - SV_DRIVE_OFFROAD: the helper also holds the throttle (config.throttle), so the car leaves the lanes. Without it the
 *   throttle stays with the default AI and its route: the car keeps the speed of the traffic and stops at red lights.
 *   A bot with no route needs it, because its AI writes no throttle.
 * - SV_DRIVE_STOP_AT: the helper brakes (throttle -1) from the stopping distance before the point, and holds the car still
 *   there. A braking car loses about config.brake of speed in each tick (default SV_DRIVE_BRAKE, measured on the real
 *   server with a traffic car), so the stopping distance is speed * speed / (2 * brake). Without the flag the helper gives the wheel back at the point: a bot
 *   gets 0 for the held parts, a real player gets the input of the client.
 * - SV_DRIVE_KEEP_ROUTE: when the drive gets stuck or loses its target, the helper gives the wheel back at once, so the
 *   route of the AI takes the car again. Without it the helper keeps the wheel until the plugin calls sv_drive_stop.
 * - SV_DRIVE_YIELD: for a real player at the wheel, the override ends when the player moves the wheel (or the throttle,
 *   when the helper holds it) away from its value at the start (SV_INPUT_YIELD). The flag is ignored for a bot.
 *   After that the drive says SV_DRIVE_YIELDED and writes nothing until the plugin calls sv_drive_init again: the player
 *   keeps the car. A plugin that wants to offer the autopilot again does it on a new request of the player.
 *
 * The plugin needs the capabilities read (the car) and write, plus ai for a bot at the wheel, or player_input for a real
 * player at the wheel. */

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
/* The default of config.brake: the speed that a braking car loses in each tick, units per tick. On the real server on
 * 2026-12-03 a traffic car at 0.2 stopped in about 6 units with the throttle at -1. */
#define SV_DRIVE_BRAKE 0.004f
enum { SV_DRIVE_IDLE, SV_DRIVE_ACTIVE, SV_DRIVE_ARRIVED, SV_DRIVE_STUCK, SV_DRIVE_LOST, SV_DRIVE_YIELDED, SV_DRIVE_ERROR };

typedef struct {
    uint32_t flags;
    uint32_t lease;       /* ticks of each renewal, 2 to 60. Default 4: one missed tick keeps the wheel. */
    uint32_t stuck_ticks; /* ticks below stuck_speed with throttle before SV_DRIVE_STUCK. Default 120. 0 turns it off. */
    float throttle;       /* throttle with SV_DRIVE_OFFROAD, -1 to 1. Default 1. */
    float arrive_radius;  /* SV_DRIVE_ARRIVED at this flat distance or less. Default 4 units. */
    float stuck_speed;    /* units per tick. Default 0.03. */
    float lead_ticks;     /* sv_drive_follow aims where the target will be after this many ticks. Default 0. */
    float brake;          /* speed lost per tick at throttle -1 (STOP_AT). Default SV_DRIVE_BRAKE; 0 or less uses it. */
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

SV_DRIVE_FN void sv_drive_defaults(SvDriveConfig *sd_config)
{
    memset(sd_config, 0, sizeof *sd_config);
    sd_config->lease = 4;
    sd_config->stuck_ticks = 120;
    sd_config->throttle = 1.0f;
    sd_config->arrive_radius = 4.0f;
    sd_config->stuck_speed = 0.03f;
    sd_config->brake = SV_DRIVE_BRAKE;
}

/* 1 when the server has input_override (N81). Without it, every call gives SV_DRIVE_ERROR with SV_INCOMPATIBLE. */
SV_DRIVE_FN int sv_drive_available(const SvGameWrite *sd_write)
{
    return sd_write && sd_write->size >= offsetof(SvGameWrite, input_override_state) + sizeof sd_write->input_override_state;
}

/* config may be NULL for the defaults. */
SV_DRIVE_FN void sv_drive_init(SvDrive *sd_drive, const SvGameRead *sd_read, const SvGameWrite *sd_write, SvOwner sd_owner,
    SvEntity sd_driver, const SvDriveConfig *sd_config)
{
    memset(sd_drive, 0, sizeof *sd_drive);
    sd_drive->read = sd_read;
    sd_drive->write = sd_write;
    sd_drive->owner = sd_owner;
    sd_drive->driver = sd_driver;
    if (sd_config)
        sd_drive->config = *sd_config;
    else
        sv_drive_defaults(&sd_drive->config);
    if (sd_drive->config.lease < 2)
        sd_drive->config.lease = 2;
    if (sd_drive->config.lease > 60)
        sd_drive->config.lease = 60;
}

/* The steering law of the default car AI (ai_playercar): the side of the direction to the point in the frame of the car.
 * The nose of a car points along -rotation[2]. A point within 45 degrees of the tail gives full lock, so the car turns
 * around. *ahead gets the cosine of the angle between the nose and the point: 1 straight ahead, -1 straight behind. */
SV_DRIVE_FN float sv_drive_steer(const SvObjectState *sd_car, SvVector sd_point, float *sd_ahead)
{
    const SvVector *sd_r1 = &sd_car->rotation[1], *sd_r2 = &sd_car->rotation[2];
    float sd_vx = sd_point.x - sd_car->position.x, sd_vy = sd_point.y - sd_car->position.y, sd_vz = sd_point.z - sd_car->position.z;
    float sd_length = sqrtf(sd_vx * sd_vx + sd_vy * sd_vy + sd_vz * sd_vz), sd_cx, sd_cy, sd_cz, sd_steer, sd_back;
    if (sd_length <= 0.0f) {
        if (sd_ahead)
            *sd_ahead = 1.0f;
        return 0.0f;
    }
    sd_vx /= sd_length;
    sd_vy /= sd_length;
    sd_vz /= sd_length;
    sd_cx = sd_r2->y * sd_vz - sd_vy * sd_r2->z;
    sd_cy = sd_vx * sd_r2->z - sd_vz * sd_r2->x;
    sd_cz = sd_vy * sd_r2->x - sd_r2->y * sd_vx;
    sd_steer = sd_r1->x * sd_cx + sd_r1->y * sd_cy + sd_r1->z * sd_cz;
    sd_back = sd_vx * sd_r2->x + sd_vy * sd_r2->y + sd_vz * sd_r2->z;
    if (sd_ahead)
        *sd_ahead = -sd_back;
    if (sd_back > 0.707f)
        return sd_steer < 0.0f ? -1.0f : 1.0f;
    return sd_steer < -1.0f ? -1.0f : sd_steer > 1.0f ? 1.0f : sd_steer;
}

/* Reads the driver and its car: the driver must sit in seat 0 of a vehicle. */
SV_DRIVE_FN SvResult sv_drive_car(const SvDrive *sd_drive, SvPlayerState *sd_player, SvObjectState *sd_car)
{
    SvHumanState sd_body;
    SvResult sd_r;
    memset(sd_player, 0, sizeof *sd_player);
    sd_player->size = sizeof *sd_player;
    memset(&sd_body, 0, sizeof sd_body);
    sd_body.size = sizeof sd_body;
    memset(sd_car, 0, sizeof *sd_car);
    sd_car->size = sizeof *sd_car;
    if ((sd_r = sd_drive->read->player(sd_drive->owner, sd_drive->driver, sd_player)) != SV_OK)
        return sd_r;
    if (!sd_player->human || (sd_r = sd_drive->read->human(sd_drive->owner, sd_player->human, &sd_body)) != SV_OK)
        return sd_player->human ? sd_r : SV_STATE;
    if (!sd_body.vehicle || sd_body.seat != 0 || sd_body.health <= 0)
        return SV_STATE;
    return sd_drive->read->object(sd_drive->owner, sd_body.vehicle, sd_car);
}

/* Gives the wheel back. Safe to call when the helper holds nothing. */
SV_DRIVE_FN void sv_drive_stop(SvDrive *sd_drive)
{
    SvInputValues sd_none;
    if (sd_drive->holding && sv_drive_available(sd_drive->write)) {
        memset(&sd_none, 0, sizeof sd_none);
        sd_none.size = sizeof sd_none;
        sd_drive->write->input_override(sd_drive->owner, sd_drive->driver, &sd_none, 0, 0, 0, 0);
    }
    sd_drive->holding = 0;
}

SV_DRIVE_FN int sv_drive_error(SvDrive *sd_drive, SvResult sd_result)
{
    sd_drive->result = sd_result;
    sd_drive->status = SV_DRIVE_ERROR;
    return sd_drive->status;
}

/* Ends the drive in a final state. With SV_DRIVE_KEEP_ROUTE the wheel goes back at once. */
SV_DRIVE_FN int sv_drive_final(SvDrive *sd_drive, int sd_status)
{
    if (sd_drive->config.flags & SV_DRIVE_KEEP_ROUTE)
        sv_drive_stop(sd_drive);
    sd_drive->status = sd_status;
    return sd_status;
}

/* 1 when a real player took the wheel back from the override of this drive (SV_INPUT_END_YIELD). */
SV_DRIVE_FN int sv_drive_yielded(SvDrive *sd_drive)
{
    SvInputOverrideState sd_state;
    if (!sd_drive->holding || !sv_drive_available(sd_drive->write))
        return 0;
    memset(&sd_state, 0, sizeof sd_state);
    sd_state.size = sizeof sd_state;
    if (sd_drive->write->input_override_state(sd_drive->owner, sd_drive->driver, &sd_state) != SV_OK)
        return 0;
    return sd_state.owner == SV_INPUT_OWNER_NONE && sd_state.ended == SV_INPUT_END_YIELD;
}

/* 1 when a car at this distance and speed should brake to stop at the point (SV_DRIVE_STOP_AT). */
SV_DRIVE_FN int sv_drive_braking(const SvDriveConfig *sd_config, float sd_distance, float sd_speed)
{
    float sd_brake = sd_config->brake > 0.0f ? sd_config->brake : SV_DRIVE_BRAKE;
    return (sd_config->flags & SV_DRIVE_STOP_AT) &&
        sd_distance <= sd_config->arrive_radius + sd_speed * sd_speed / (2.0f * sd_brake);
}

/* The input of one tick: the wheel toward the point, and the throttle with OFFROAD (config.throttle) or STOP_AT (-1 while
 * braking, with the wheel straight). Gives the parts to hold. *flags gets SV_INPUT_YIELD for a real player with
 * SV_DRIVE_YIELD. */
SV_DRIVE_FN uint32_t sv_drive_build(const SvDriveConfig *sd_config, const SvObjectState *sd_car, SvVector sd_point, int sd_braking,
    int sd_is_bot, SvInputValues *sd_values, uint32_t *sd_flags)
{
    uint32_t sd_parts = SV_INPUT_AXIS_1;
    memset(sd_values, 0, sizeof *sd_values);
    sd_values->size = sizeof *sd_values;
    sd_values->axes[1] = sd_braking ? 0.0f : sv_drive_steer(sd_car, sd_point, NULL);
    if (sd_config->flags & (SV_DRIVE_OFFROAD | SV_DRIVE_STOP_AT)) {
        sd_parts |= SV_INPUT_AXIS_3;
        sd_values->axes[3] = sd_braking ? -1.0f : sd_config->throttle;
    }
    *sd_flags = (sd_config->flags & SV_DRIVE_YIELD) && !sd_is_bot ? SV_INPUT_YIELD : 0;
    return sd_parts;
}

/* Counts the ticks in which the car should move (pushing: a throttle above 0.1) but stays below stuck_speed. 1 when the
 * count reaches stuck_ticks. */
SV_DRIVE_FN int sv_drive_check_stuck(SvDrive *sd_drive, float sd_speed, int sd_pushing)
{
    if (sd_pushing && sd_speed < sd_drive->config.stuck_speed)
        ++sd_drive->still;
    else
        sd_drive->still = 0;
    return sd_drive->config.stuck_ticks && sd_drive->still >= sd_drive->config.stuck_ticks;
}

/* One tick of a drive to a point. Call it once in each tick. SV_DRIVE_ARRIVED is not final: without STOP_AT the wheel goes
 * back at the point, but if the car then leaves arrive_radius and the plugin still calls, the helper takes the wheel again
 * (a follow drive needs this, as the target moves on). A plugin that is done stops calling or calls sv_drive_stop. */
SV_DRIVE_FN int sv_drive_point(SvDrive *sd_drive, SvVector sd_point)
{
    SvPlayerState sd_player;
    SvObjectState sd_car;
    SvInputValues sd_values;
    uint32_t sd_parts, sd_flags;
    float sd_dx, sd_dz, sd_speed;
    int sd_arrived;
    SvResult sd_r;
    sd_drive->result = SV_OK;
    if (!sv_drive_available(sd_drive->write))
        return sv_drive_error(sd_drive, SV_INCOMPATIBLE);
    if (sd_drive->status == SV_DRIVE_YIELDED)
        return sd_drive->status;
    if ((sd_r = sv_drive_car(sd_drive, &sd_player, &sd_car)) != SV_OK) {
        sd_drive->holding = 0;
        return sv_drive_error(sd_drive, sd_r);
    }
    if (sv_drive_yielded(sd_drive)) {
        sd_drive->holding = 0;
        sd_drive->status = SV_DRIVE_YIELDED;
        return sd_drive->status;
    }
    sd_dx = sd_point.x - sd_car.position.x;
    sd_dz = sd_point.z - sd_car.position.z;
    sd_drive->distance = sqrtf(sd_dx * sd_dx + sd_dz * sd_dz);
    sd_speed = sqrtf(sd_car.velocity.x * sd_car.velocity.x + sd_car.velocity.z * sd_car.velocity.z);
    sd_arrived = sd_drive->distance <= sd_drive->config.arrive_radius;
    /* Without STOP_AT the wheel goes back at the point, so the lease does not keep the throttle on. */
    if (sd_arrived && !(sd_drive->config.flags & SV_DRIVE_STOP_AT)) {
        sv_drive_stop(sd_drive);
        sd_drive->still = 0;
        sd_drive->status = SV_DRIVE_ARRIVED;
        return sd_drive->status;
    }
    sd_parts = sv_drive_build(&sd_drive->config, &sd_car, sd_point, sv_drive_braking(&sd_drive->config, sd_drive->distance, sd_speed),
        sd_player.is_bot, &sd_values, &sd_flags);
    sd_drive->steer = sd_values.axes[1];
    sd_r = sd_drive->write->input_override(sd_drive->owner, sd_drive->driver, &sd_values, sd_parts, 0, sd_drive->config.lease, sd_flags);
    if (sd_r != SV_OK) {
        sd_drive->holding = 0;
        return sv_drive_error(sd_drive, sd_r);
    }
    sd_drive->holding = 1;
    if (sd_arrived) {
        sd_drive->still = 0;
        sd_drive->status = SV_DRIVE_ARRIVED;
        return sd_drive->status;
    }
    /* The throttle of the last tick: the input of the player, which needs only read. */
    if (sv_drive_check_stuck(sd_drive, sd_speed, (sd_parts & SV_INPUT_AXIS_3) ? sd_values.axes[3] > 0.1f : sd_player.input_axes[3] > 0.1f))
        return sv_drive_final(sd_drive, SV_DRIVE_STUCK);
    sd_drive->status = SV_DRIVE_ACTIVE;
    return sd_drive->status;
}

/* The place and the velocity of a target: a player (its body), a human or an object. A human in a vehicle moves with
 * the vehicle, so its velocity is the velocity of the vehicle. 0 when the target is gone, has no body or has no health. */
SV_DRIVE_FN int sv_drive_target(const SvDrive *sd_drive, SvEntity sd_target, SvVector *sd_point, SvVector *sd_velocity)
{
    SvPlayerState sd_player;
    SvHumanState sd_human;
    SvObjectState sd_object;
    memset(&sd_player, 0, sizeof sd_player);
    sd_player.size = sizeof sd_player;
    memset(&sd_human, 0, sizeof sd_human);
    sd_human.size = sizeof sd_human;
    memset(&sd_object, 0, sizeof sd_object);
    sd_object.size = sizeof sd_object;
    if (sd_drive->read->player(sd_drive->owner, sd_target, &sd_player) == SV_OK) {
        if (!sd_player.human)
            return 0;
        sd_target = sd_player.human;
    }
    if (sd_drive->read->human(sd_drive->owner, sd_target, &sd_human) == SV_OK) {
        if (sd_human.health <= 0)
            return 0;
        *sd_point = sd_human.position;
        *sd_velocity = sd_human.velocity;
        if (sd_human.vehicle && sd_drive->read->object(sd_drive->owner, sd_human.vehicle, &sd_object) == SV_OK)
            *sd_velocity = sd_object.velocity;
        return 1;
    }
    if (sd_drive->read->object(sd_drive->owner, sd_target, &sd_object) == SV_OK) {
        *sd_point = sd_object.position;
        *sd_velocity = sd_object.velocity;
        return 1;
    }
    return 0;
}

/* One tick of a drive after a target: a player (the helper follows its body), a human (on foot or in a car) or an object.
 * The helper aims where the target will be after config.lead_ticks ticks. A target that is gone, a player with no body,
 * or a human with no health gives SV_DRIVE_LOST. */
SV_DRIVE_FN int sv_drive_follow(SvDrive *sd_drive, SvEntity sd_target)
{
    SvVector sd_point, sd_velocity;
    if (!sv_drive_available(sd_drive->write))
        return sv_drive_error(sd_drive, SV_INCOMPATIBLE);
    if (!sv_drive_target(sd_drive, sd_target, &sd_point, &sd_velocity))
        return sv_drive_final(sd_drive, SV_DRIVE_LOST);
    sd_point.x += sd_velocity.x * sd_drive->config.lead_ticks;
    sd_point.z += sd_velocity.z * sd_drive->config.lead_ticks;
    return sv_drive_point(sd_drive, sd_point);
}

#endif
