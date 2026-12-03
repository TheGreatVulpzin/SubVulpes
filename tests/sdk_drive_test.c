/* Checks the drive helper of the SDK (sv_drive.h) with fake read and write tables and a simple car.
 * The car of the test turns as the real server showed on 2026-12-02: steering +1 lowers atan2(rotation[2].x, rotation[2].z),
 * and the nose points along -rotation[2]. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sv_drive.h"

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #test); exit(1); } } while (0)

enum { DRIVER = 1, DRIVER_BODY = 2, CAR = 3, TARGET = 4, BOX = 5, TARGET_PLAYER = 6, GHOST_PLAYER = 7 };

static struct {
    float x, z, yaw, speed;      /* the car */
    float ai_throttle;           /* the throttle that the fake AI gives when the helper does not hold it */
    int blocked, is_bot, seat, target_health, target_gone, box_gone;
    float tx, tz, tvx, tvz;      /* the target human */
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
    out->applied.axes[3] = w.applied_throttle;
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
    /* Without STOP_AT and KEEP_ROUTE the helper stops writing, and the lease runs out. */
    i = w.calls;
    CHECK(sv_drive_point(&d, vec(40, 0, 30)) == SV_DRIVE_ARRIVED);
    CHECK(w.calls == i);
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
    reset_world();
    start(&d, SV_DRIVE_KEEP_ROUTE | SV_DRIVE_OFFROAD);
    status = SV_DRIVE_ACTIVE;
    for (i = 0; i < 2000 && status == SV_DRIVE_ACTIVE; ++i) {
        status = sv_drive_point(&d, vec(0, 0, -30));
        step();
    }
    CHECK(status == SV_DRIVE_ARRIVED && w.parts == 0 && !d.holding);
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
    check_follow();
    check_yield();
    check_errors();
    puts("SDK_DRIVE_PASS");
    return 0;
}
