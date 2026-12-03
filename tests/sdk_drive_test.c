/* Checks the drive helper of the SDK (sv_drive.h) with fake read and write tables and a simple car.
 * The car of the test turns as the real server showed on 2026-12-02: steering +1 lowers atan2(rotation[2].x, rotation[2].z),
 * and the nose points along -rotation[2]. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sv_drive.h"

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #test); exit(1); } } while (0)

enum { DRIVER = 1, DRIVER_BODY = 2, CAR = 3, TARGET = 4, BOX = 5, TARGET_PLAYER = 6, GHOST_PLAYER = 7, TARGET_CAR = 8 };

static struct {
    float x, z, yaw, speed;      /* the car */
    float ai_throttle;           /* the throttle that the fake AI gives when the helper does not hold it */
    int blocked, is_bot, seat, target_health, target_gone, box_gone, target_in_car;
    float tx, tz, tvx, tvz;      /* the target human */
    float cvx;                   /* the speed along x of the car of the target */
    /* The last input_override call. */
    int calls;
    SvInputValues values;
    uint32_t parts, button_mask, ticks, flags;
    SvResult answer;
    /* What input_override_state gives. */
    uint32_t owner, ended;
    float applied_throttle;
} w;

static SvVector vec(float x, float y, float z)
{
    SvVector v;
    v.x = x;
    v.y = y;
    v.z = z;
    return v;
}

static SvResult SV_CALL read_player(SvOwner owner, SvEntity entity, SvPlayerState *out)
{
    (void)owner;
    if (entity == TARGET_PLAYER || entity == GHOST_PLAYER) {
        out->human = entity == TARGET_PLAYER ? TARGET : 0;
        return SV_OK;
    }
    if (entity != DRIVER || out->size < sizeof *out)
        return SV_NOT_FOUND;
    out->human = DRIVER_BODY;
    out->is_bot = w.is_bot;
    /* The input of the last tick, which a plugin reads with read. */
    out->input_axes[3] = w.applied_throttle;
    return SV_OK;
}

static SvResult SV_CALL read_human(SvOwner owner, SvEntity entity, SvHumanState *out)
{
    (void)owner;
    if (entity == DRIVER_BODY) {
        out->vehicle = CAR;
        out->seat = w.seat;
        out->health = 100;
        return SV_OK;
    }
    if (entity == TARGET && !w.target_gone) {
        out->health = w.target_health;
        out->position = vec(w.tx, 0, w.tz);
        out->velocity = vec(w.tvx, 0, w.tvz);
        out->vehicle = w.target_in_car ? TARGET_CAR : 0;
        return SV_OK;
    }
    return SV_NOT_FOUND;
}

static SvResult SV_CALL read_object(SvOwner owner, SvEntity entity, SvObjectState *out)
{
    float s = sinf(w.yaw), c = cosf(w.yaw);
    (void)owner;
    if (entity == BOX && !w.box_gone) {
        out->position = vec(-20, 0, 0);
        return SV_OK;
    }
    if (entity == TARGET_CAR) {
        out->position = vec(w.tx, 0, w.tz);
        out->velocity = vec(w.cvx, 0, 0);
        return SV_OK;
    }
    if (entity != CAR)
        return SV_NOT_FOUND;
    out->position = vec(w.x, 0, w.z);
    out->rotation[0] = vec(c, 0, -s);
    out->rotation[1] = vec(0, 1, 0);
    out->rotation[2] = vec(s, 0, c);
    out->velocity = vec(-s * w.speed, 0, -c * w.speed);
    return SV_OK;
}

static SvResult SV_CALL write_override(SvOwner owner, SvEntity player, const SvInputValues *values, uint32_t parts,
    uint32_t button_mask, uint32_t ticks, uint32_t flags)
{
    (void)owner;
    CHECK(player == DRIVER && values && values->size == sizeof *values);
    ++w.calls;
    w.values = *values;
    w.parts = parts;
    w.button_mask = button_mask;
    w.ticks = ticks;
    w.flags = flags;
    if (w.answer == SV_OK)
        w.owner = parts ? SV_INPUT_OWNER_MINE : SV_INPUT_OWNER_NONE;
    return w.answer;
}

static SvResult SV_CALL write_state(SvOwner owner, SvEntity player, SvInputOverrideState *out)
{
    (void)owner;
    CHECK(player == DRIVER && out->size == sizeof *out);
    out->owner = w.owner;
    out->ended = w.ended;
    /* As for a plugin without read: applied stays 0, so the helper must not need it. */
    return SV_OK;
}

/* One tick of the car: the steering of the last call, and the throttle of the helper or of the fake AI. */
static void step(void)
{
    int held = (w.parts & SV_INPUT_AXIS_3) != 0;
    float throttle = held ? w.values.axes[3] : w.ai_throttle;
    float steer = (w.parts & SV_INPUT_AXIS_1) ? w.values.axes[1] : 0.0f;
    w.applied_throttle = throttle;
    w.speed += 0.01f * throttle - 0.02f * w.speed;
    if (w.speed < 0.0f)
        w.speed = 0.0f;
    if (w.blocked)
        w.speed = 0.0f;
    w.yaw -= 0.15f * steer * w.speed;
    w.x += -sinf(w.yaw) * w.speed;
    w.z += -cosf(w.yaw) * w.speed;
}

static SvGameRead fake_read;
static SvGameWrite fake_write;

static void reset_world(void)
{
    memset(&w, 0, sizeof w);
    w.is_bot = 1;
    w.target_health = 100;
    w.answer = SV_OK;
}

static void start(SvDrive *d, uint32_t flags)
{
    SvDriveConfig config;
    sv_drive_defaults(&config);
    config.flags = flags;
    sv_drive_init(d, &fake_read, &fake_write, 7, DRIVER, &config);
}

static void check_law(void)
{
    SvObjectState car;
    float ahead, left, right;
    reset_world();
    memset(&car, 0, sizeof car);
    car.size = sizeof car;
    read_object(0, CAR, &car);
    /* The car faces -z. */
    CHECK(fabsf(sv_drive_steer(&car, vec(0, 0, -10), &ahead)) < 1e-6f && ahead > 0.99f);
    right = sv_drive_steer(&car, vec(5, 0, -10), NULL);
    left = sv_drive_steer(&car, vec(-5, 0, -10), NULL);
    CHECK(right > 0.0f && left < 0.0f && fabsf(right + left) < 1e-6f);
    /* A point behind the car gives full lock. */
    CHECK(fabsf(sv_drive_steer(&car, vec(1, 0, 10), &ahead)) == 1.0f && ahead < -0.7f);
    CHECK(sv_drive_steer(&car, car.position, &ahead) == 0.0f);
}

/* An off-road drive reaches a point to the side and behind the car. */
static void check_offroad(void)
{
    SvDrive d;
    int i, status = SV_DRIVE_ACTIVE;
    reset_world();
    start(&d, SV_DRIVE_OFFROAD);
    for (i = 0; i < 2000 && status == SV_DRIVE_ACTIVE; ++i) {
        status = sv_drive_point(&d, vec(40, 0, 30));
        if (status == SV_DRIVE_ACTIVE) {
            CHECK(w.parts == (SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3) && w.ticks == 4 && w.flags == 0);
            CHECK(w.values.axes[3] == 1.0f && w.values.axes[1] >= -1.0f && w.values.axes[1] <= 1.0f);
        }
        step();
    }
    CHECK(status == SV_DRIVE_ARRIVED && d.distance <= 4.0f);
    /* Without STOP_AT the wheel goes back at the point at once, so the lease does not keep the throttle on. */
    CHECK(w.parts == 0 && !d.holding);
    {
        float at_point = w.speed;
        CHECK(at_point > 0.1f);
        for (i = 0; i < 60; ++i)
            step();
        CHECK(w.speed < at_point * 0.5f);
        /* ARRIVED is not final: when the car coasts out of the radius and the plugin still calls, the helper takes the wheel. */
        w.x = 0;
        w.z = 0;
        CHECK(sv_drive_point(&d, vec(40, 0, 30)) == SV_DRIVE_ACTIVE && d.holding && w.parts != 0);
    }
}

/* Without OFFROAD only the wheel is held: the throttle stays with the AI. */
static void check_wheel_only(void)
{
    SvDrive d;
    int i, status = SV_DRIVE_ACTIVE;
    reset_world();
    w.ai_throttle = 0.5f;
    start(&d, 0);
    for (i = 0; i < 2000 && status == SV_DRIVE_ACTIVE; ++i) {
        status = sv_drive_point(&d, vec(-30, 0, -40));
        if (status == SV_DRIVE_ACTIVE)
            CHECK(w.parts == SV_INPUT_AXIS_1);
        step();
    }
    CHECK(status == SV_DRIVE_ARRIVED);
}

/* STOP_AT brakes at the point. KEEP_ROUTE gives the wheel back at once. */
static void check_stop_and_keep(void)
{
    SvDrive d;
    int i, status = SV_DRIVE_ACTIVE;
    reset_world();
    start(&d, SV_DRIVE_STOP_AT);
    for (i = 0; i < 2000 && status == SV_DRIVE_ACTIVE; ++i) {
        status = sv_drive_point(&d, vec(0, 0, -30));
        step();
    }
    CHECK(status == SV_DRIVE_ARRIVED && w.parts == (SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3) && w.values.axes[3] == -1.0f);
    for (i = 0; i < 300; ++i) {
        CHECK(sv_drive_point(&d, vec(0, 0, -30)) == SV_DRIVE_ARRIVED);
        step();
    }
    CHECK(w.speed < 0.01f);
}

/* KEEP_ROUTE gives the wheel back when the drive gets stuck and when it loses its target. Without it the helper keeps it. */
static void check_keep_route(void)
{
    SvDrive d;
    int i, status = SV_DRIVE_ACTIVE;
    reset_world();
    w.blocked = 1;
    start(&d, SV_DRIVE_KEEP_ROUTE | SV_DRIVE_OFFROAD);
    for (i = 0; i < 200 && status == SV_DRIVE_ACTIVE; ++i) {
        status = sv_drive_point(&d, vec(0, 0, -50));
        step();
    }
    CHECK(status == SV_DRIVE_STUCK && w.parts == 0 && !d.holding);
    reset_world();
    w.tz = -60;
    start(&d, SV_DRIVE_KEEP_ROUTE | SV_DRIVE_OFFROAD);
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_ACTIVE && w.parts != 0 && d.holding);
    w.target_gone = 1;
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_LOST && w.parts == 0 && !d.holding);
    reset_world();
    w.tz = -60;
    start(&d, SV_DRIVE_OFFROAD);
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_ACTIVE);
    w.target_gone = 1;
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_LOST && w.parts != 0 && d.holding);
}

/* A human in a car moves with the car: the lead uses the velocity of the car, not of the body. */
static void check_target_in_car(void)
{
    SvDrive d;
    SvDriveConfig config;
    reset_world();
    w.tz = -40;
    w.target_in_car = 1;
    w.cvx = 0.5f;
    sv_drive_defaults(&config);
    config.lead_ticks = 100;
    sv_drive_init(&d, &fake_read, &fake_write, 7, DRIVER, &config);
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_ACTIVE);
    /* The point is 50 units along x from the target: sqrt(50 * 50 + 40 * 40). */
    CHECK(fabsf(d.distance - 64.03f) < 0.05f);
    w.target_in_car = 0;
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_ACTIVE && fabsf(d.distance - 40.0f) < 0.05f);
}

/* The parts of sv_drive_point, each alone. */
static void check_parts(void)
{
    SvDriveConfig config;
    SvObjectState car;
    SvInputValues v;
    SvDrive d;
    uint32_t flags;
    reset_world();
    memset(&car, 0, sizeof car);
    car.size = sizeof car;
    read_object(0, CAR, &car);
    sv_drive_defaults(&config);
    /* build: the wheel alone, then the throttle with OFFROAD, the brake at the point with STOP_AT, and the yield flag. */
    CHECK(sv_drive_build(&config, &car, vec(5, 0, -10), 0, 1, &v, &flags) == SV_INPUT_AXIS_1 && v.axes[1] > 0.0f &&
        v.axes[3] == 0.0f && flags == 0 && v.size == sizeof v);
    config.flags = SV_DRIVE_OFFROAD;
    config.throttle = 0.7f;
    CHECK(sv_drive_build(&config, &car, vec(5, 0, -10), 0, 1, &v, &flags) == (SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3) &&
        v.axes[3] == 0.7f);
    config.flags = SV_DRIVE_STOP_AT;
    CHECK(sv_drive_build(&config, &car, vec(5, 0, -10), 1, 1, &v, &flags) == (SV_INPUT_AXIS_1 | SV_INPUT_AXIS_3) &&
        v.axes[1] == 0.0f && v.axes[3] == -1.0f);
    config.flags = SV_DRIVE_YIELD;
    CHECK(sv_drive_build(&config, &car, vec(5, 0, -10), 0, 0, &v, &flags) == SV_INPUT_AXIS_1 && flags == SV_INPUT_YIELD);
    CHECK(sv_drive_build(&config, &car, vec(5, 0, -10), 0, 1, &v, &flags) == SV_INPUT_AXIS_1 && flags == 0);
    /* braking: only with STOP_AT, from the stopping distance before the point. */
    sv_drive_defaults(&config);
    CHECK(!sv_drive_braking(&config, 1.0f, 0.0f));
    config.flags = SV_DRIVE_STOP_AT;
    CHECK(sv_drive_braking(&config, 4.0f, 0.0f) && !sv_drive_braking(&config, 4.5f, 0.0f));
    /* At 0.2 in each tick the car needs 0.04 / 0.008 = 5 units more. */
    CHECK(sv_drive_braking(&config, 8.9f, 0.2f) && !sv_drive_braking(&config, 9.1f, 0.2f));
    /* config.brake tunes the distance (a weaker brake needs more), and 0 uses the default. */
    config.brake = 0.002f;
    CHECK(sv_drive_braking(&config, 13.9f, 0.2f) && !sv_drive_braking(&config, 14.1f, 0.2f));
    config.brake = 0.0f;
    CHECK(sv_drive_braking(&config, 8.9f, 0.2f) && !sv_drive_braking(&config, 9.1f, 0.2f));
    /* check_stuck: only ticks with throttle and no speed count, and stuck_ticks 0 turns it off. */
    sv_drive_defaults(&config);
    config.stuck_ticks = 3;
    sv_drive_init(&d, &fake_read, &fake_write, 7, DRIVER, &config);
    CHECK(!sv_drive_check_stuck(&d, 0.0f, 1) && !sv_drive_check_stuck(&d, 0.0f, 1));
    CHECK(!sv_drive_check_stuck(&d, 0.0f, 0) && d.still == 0);
    CHECK(!sv_drive_check_stuck(&d, 0.0f, 1) && !sv_drive_check_stuck(&d, 0.5f, 1) && d.still == 0);
    CHECK(!sv_drive_check_stuck(&d, 0.0f, 1) && !sv_drive_check_stuck(&d, 0.0f, 1) && sv_drive_check_stuck(&d, 0.0f, 1));
    d.config.stuck_ticks = 0;
    CHECK(!sv_drive_check_stuck(&d, 0.0f, 1));
    /* yielded: only while the helper holds the wheel, and only for an end by a move of the player. */
    CHECK(!sv_drive_yielded(&d));
    d.holding = 1;
    w.owner = SV_INPUT_OWNER_MINE;
    CHECK(!sv_drive_yielded(&d));
    w.owner = SV_INPUT_OWNER_NONE;
    w.ended = SV_INPUT_END_TICKS;
    CHECK(!sv_drive_yielded(&d));
    w.ended = SV_INPUT_END_YIELD;
    CHECK(sv_drive_yielded(&d));
}

static void check_stuck(void)
{
    SvDrive d;
    int i, status = SV_DRIVE_ACTIVE;
    reset_world();
    w.blocked = 1;
    start(&d, SV_DRIVE_OFFROAD);
    for (i = 0; i < 119; ++i) {
        CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_ACTIVE);
        step();
    }
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_STUCK);
    /* Wheel only: stuck only while the AI gives throttle. */
    reset_world();
    w.blocked = 1;
    start(&d, 0);
    for (i = 0; i < 300; ++i) {
        status = sv_drive_point(&d, vec(0, 0, -50));
        step();
    }
    CHECK(status == SV_DRIVE_ACTIVE);
    w.ai_throttle = 0.8f;
    for (i = 0; i < 130 && status == SV_DRIVE_ACTIVE; ++i) {
        status = sv_drive_point(&d, vec(0, 0, -50));
        step();
    }
    CHECK(status == SV_DRIVE_STUCK);
}

/* Follow a moving human, then lose it. */
static void check_follow(void)
{
    SvDrive d;
    SvDriveConfig config;
    int i, status = SV_DRIVE_ACTIVE;
    reset_world();
    w.tx = 30;
    w.tz = -60;
    w.tvx = 0.03f;
    sv_drive_defaults(&config);
    config.flags = SV_DRIVE_OFFROAD;
    config.lead_ticks = 20;
    sv_drive_init(&d, &fake_read, &fake_write, 7, DRIVER, &config);
    for (i = 0; i < 3000 && status == SV_DRIVE_ACTIVE; ++i) {
        status = sv_drive_follow(&d, TARGET);
        step();
        w.tx += w.tvx;
    }
    CHECK(status == SV_DRIVE_ARRIVED);
    w.target_health = 0;
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_LOST);
    w.target_gone = 1;
    CHECK(sv_drive_follow(&d, TARGET) == SV_DRIVE_LOST);
    /* A player is followed through its body, and a player with no body is lost. */
    w.target_health = 100;
    w.target_gone = 0;
    w.tx += 50;
    sv_drive_init(&d, &fake_read, &fake_write, 7, DRIVER, &config);
    CHECK(sv_drive_follow(&d, TARGET_PLAYER) == SV_DRIVE_ACTIVE && w.parts != 0);
    CHECK(sv_drive_follow(&d, GHOST_PLAYER) == SV_DRIVE_LOST);
    /* An object is a target too. */
    sv_drive_init(&d, &fake_read, &fake_write, 7, DRIVER, &config);
    CHECK(sv_drive_follow(&d, BOX) == SV_DRIVE_ACTIVE);
    w.box_gone = 1;
    CHECK(sv_drive_follow(&d, BOX) == SV_DRIVE_LOST);
}

/* A real player gets the yield flag. When the player takes the wheel, the helper stops writing. */
static void check_yield(void)
{
    SvDrive d;
    int calls;
    reset_world();
    w.is_bot = 0;
    start(&d, SV_DRIVE_YIELD | SV_DRIVE_OFFROAD);
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_ACTIVE && w.flags == SV_INPUT_YIELD);
    w.owner = SV_INPUT_OWNER_NONE;
    w.ended = SV_INPUT_END_YIELD;
    calls = w.calls;
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_YIELDED && !d.holding);
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_YIELDED && w.calls == calls);
    /* A bot never gets the flag. */
    reset_world();
    start(&d, SV_DRIVE_YIELD);
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_ACTIVE && w.flags == 0);
}

static void check_errors(void)
{
    SvDrive d;
    SvGameWrite old = fake_write;
    reset_world();
    start(&d, 0);
    w.answer = SV_CONFLICT;
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_ERROR && d.result == SV_CONFLICT && !d.holding);
    w.answer = SV_OK;
    w.seat = 1;
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_ERROR && d.result == SV_STATE);
    w.seat = 0;
    /* A server without input_override. */
    old.size = (uint32_t)offsetof(SvGameWrite, input_override);
    sv_drive_init(&d, &fake_read, &old, 7, DRIVER, NULL);
    CHECK(!sv_drive_available(&old) && sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_ERROR && d.result == SV_INCOMPATIBLE);
    /* sv_drive_yielded on its own does not read past the short table, even while the helper holds the wheel. */
    d.holding = 1;
    CHECK(!sv_drive_yielded(&d));
    d.holding = 0;
    /* The lease stays in 2 to 60, and stop sends parts 0 once. */
    {
        SvDriveConfig config;
        sv_drive_defaults(&config);
        config.lease = 0;
        sv_drive_init(&d, &fake_read, &fake_write, 7, DRIVER, &config);
        CHECK(d.config.lease == 2);
        config.lease = 1000;
        sv_drive_init(&d, &fake_read, &fake_write, 7, DRIVER, &config);
        CHECK(d.config.lease == 60);
    }
    CHECK(sv_drive_point(&d, vec(0, 0, -50)) == SV_DRIVE_ACTIVE && w.ticks == 60);
    sv_drive_stop(&d);
    CHECK(w.parts == 0 && !d.holding);
    w.calls = 0;
    sv_drive_stop(&d);
    CHECK(w.calls == 0);
}

int main(void)
{
    fake_read.size = sizeof fake_read;
    fake_read.player = read_player;
    fake_read.human = read_human;
    fake_read.object = read_object;
    fake_write.size = sizeof fake_write;
    fake_write.input_override = write_override;
    fake_write.input_override_state = write_state;
    check_law();
    check_offroad();
    check_wheel_only();
    check_stop_and_keep();
    check_stuck();
    check_keep_route();
    check_target_in_car();
    check_parts();
    check_follow();
    check_yield();
    check_errors();
    puts("SDK_DRIVE_PASS");
    return 0;
}
