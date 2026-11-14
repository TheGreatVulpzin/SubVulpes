/* A probe plugin: two bots fight in the real server, with no player and no client, and the plugin writes what the shooter aims at.
 * tests/probe_run.ps1 builds it and runs the real server with it. The lines start with PROBE in the server log. It is a tool to find
 * why a bot shoots at nothing. It is not part of ctest, because it needs the game data. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_game_events.h"
#include "sv_game_read.h"
#include "sv_game_write.h"
#include "sv_game_ai.h"
#include "sv_game_props.h"
#include "sv_server.h"
#include "sv_plugins_api.h"

#define TIMER_SETUP 1u
#define TIMER_LOG 2u
#define LOG_MAX 10

static const SvHost *host;
static SvOwner self;
static const SvGameRead *game;
static const SvGameWrite *change;
static const SvGameAi *ai;
static const SvGameProps *props;
static const SvServerControl *control;
static SvEntity shooter, target, shooter_human, target_human, gun_entity;
static int shots, logs, mode;

static void say(const char *format, ...)
{
    char text[200];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    host->log(self, text);
}

static uint32_t prop(const char *name)
{
    uint32_t id = 0;
    if (props->find(self, name, &id) != SV_OK)
        say("PROBE no property %s", name);
    return id;
}

static SvResult set_int(const char *name, SvEntity entity, int value)
{
    SvValue v;
    v.i = value;
    return props->set(self, prop(name), entity, 0, v);
}

static SvVector at(SvVector base, float dx, float dy, float dz)
{
    SvVector r = { base.x + dx, base.y + dy, base.z + dz };
    return r;
}

static void setup(void)
{
    SvWorldState world = { sizeof world };
    SvVector spawn;
    SvEntity gun = 0, magazine = 0;
    SvResult r = game->world(self, &world);
    const char *mode_text = getenv("SV_PROBE_MODE");
    mode = mode_text ? atoi(mode_text) : 0;
    spawn = world.spawn;
    say("PROBE spawn %.1f %.1f %.1f, mode %d", spawn.x, spawn.y, spawn.z, mode);
    r = change->npc_create(self, at(spawn, 1.0f, 1.0f, 1.0f), 0.0f, "Shooter", &shooter, &shooter_human);
    say("PROBE shooter %d", (int)r);
    r = change->npc_create(self, at(spawn, 1.0f, 1.0f, 15.0f), 0.0f, "Target", &target, &target_human);
    say("PROBE target %d", (int)r);
    /* A bot never shoots a human of its own team that stands in its line of fire (friend_in_line). Both bots start in team 7 in the world mode,
     * so the target goes to team 3. */
    r = set_int("player.team", target, 3);
    say("PROBE target team %d", (int)r);
    r = change->item_create(self, 6, at(spawn, 1.0f, 1.5f, 1.0f), &gun);
    gun_entity = gun;
    say("PROBE gun %d", (int)r);
    r = change->item_create(self, 7, at(spawn, 1.0f, 1.5f, 1.0f), &magazine);
    say("PROBE magazine %d", (int)r);
    r = set_int("item.ammo", magazine, 1000);
    say("PROBE ammo %d", (int)r);
    r = change->item_attach(self, gun, magazine);
    say("PROBE attach %d", (int)r);
    r = change->item_equip(self, gun, shooter_human, 0);
    if (r == SV_CONFLICT)
        r = change->item_equip(self, gun, shooter_human, 1);
    say("PROBE equip %d", (int)r);
    r = set_int("human.health", target_human, 1000);
    say("PROBE health %d", (int)r);
    r = ai->target(self, shooter, target_human);
    say("PROBE target set %d", (int)r);
    /* Mode 0 is what the test room does: the aim bit is on. Mode 1 leaves it off. Mode 2 makes the shooter look at the target first.
     * Mode 3 sets only the target, with no policy of the plugin. */
    if (mode != 3 && mode != 4) {
        r = ai->shot_chance(self, shooter, 100);
        if (r == SV_OK)
            r = ai->perception(self, shooter, 2);
        if (r == SV_OK)
            r = ai->aim_mode(self, shooter, mode == 1 ? 0 : 1);
    }
    say("PROBE ai %d", (int)r);
    if (mode == 4) {
        /* Only the button bit 2, with the posture of the game. */
        SvAiInput input = { sizeof input };
        input.buttons = 2;
        r = ai->override_input_partial(self, shooter, &input, SV_AI_PART_BUTTONS, 2, 3000);
        say("PROBE button bit %d", (int)r);
    }
    if (mode == 2) {
        SvAiAimTarget aim = { sizeof aim };
        aim.kind = SV_AIM_ENTITY;
        aim.entity = target_human;
        r = ai->aim_at(self, shooter, &aim, 120);
        say("PROBE aim_at %d", (int)r);
    }
    host->after(self, 50, TIMER_LOG);
}

static void report(void)
{
    SvHumanState a = { sizeof a }, b = { sizeof b };
    SvLineHit hit = { sizeof hit };
    SvValue health;
    double want_yaw, dx, dz;
    SvResult r1 = game->human(self, shooter_human, &a), r2 = game->human(self, target_human, &b);
    if (r1 != SV_OK || r2 != SV_OK) {
        say("PROBE humans %d %d", (int)r1, (int)r2);
        return;
    }
    dx = (double)b.position.x - a.position.x;
    dz = (double)b.position.z - a.position.z;
    want_yaw = atan2(dx, -dz);
    health.i = 0;
    props->get(self, prop("human.health"), target_human, 0, &health);
    game->aim(self, shooter_human, 60.0f, SV_LINE_ALL, &hit);
    {
        SvBoneState head = { sizeof head }, hand = { sizeof hand };
        game->bone(self, shooter_human, 2, &head);
        game->bone(self, shooter_human, 8, &hand);
        say("PROBE   body axis %.2f pitch %.2f | head yaw %.2f pitch %.2f at %.1f %.1f %.1f | hand yaw %.2f pitch %.2f at %.1f %.1f %.1f",
            a.axis, a.pitch, atan2(-head.rotation[2].x, head.rotation[2].z), asin(head.rotation[2].y),
            head.position.x, head.position.y, head.position.z, atan2(-hand.rotation[1].x, hand.rotation[1].z), asin(hand.rotation[1].y),
            hand.position.x, hand.position.y, hand.position.z);
    }
    {
        /* The bullet leaves along +rot[2] of the gun item (item_logic.c). How near does that line pass to the chest of the target? */
        SvItemState gun = { sizeof gun };
        SvBoneState chest = { sizeof chest };
        if (game->item(self, gun_entity, &gun) == SV_OK && game->bone(self, target_human, 1, &chest) == SV_OK) {
            double fx = gun.rotation[2].x, fy = gun.rotation[2].y, fz = gun.rotation[2].z;
            double tx = chest.position.x - gun.position.x, ty = chest.position.y - gun.position.y, tz = chest.position.z - gun.position.z;
            double along = tx * fx + ty * fy + tz * fz;
            double px = tx - along * fx, py = ty - along * fy, pz = tz - along * fz;
            SvLineHit plus = { sizeof plus }, minus = { sizeof minus };
            SvVector from = gun.position, far_plus = at(from, (float)(fx * 30.0), (float)(fy * 30.0), (float)(fz * 30.0));
            SvVector far_minus = at(from, (float)(-fx * 30.0), (float)(-fy * 30.0), (float)(-fz * 30.0));
            game->line(self, from, far_plus, SV_LINE_HUMANS, shooter_human, &plus);
            game->line(self, from, far_minus, SV_LINE_HUMANS, shooter_human, &minus);
            say("PROBE   line along +rot2 hits kind %u target %d, along -rot2 hits kind %u target %d", plus.kind, plus.entity == target_human,
                minus.kind, minus.entity == target_human);
            say("PROBE   gun forward yaw %.2f pitch %.2f at %.1f %.1f %.1f, rounds %d | the line passes the chest at %.2f units (along %.1f)",
                atan2(fx, -fz), asin(fy), gun.position.x, gun.position.y, gun.position.z, gun.ammo, sqrt(px * px + py * py + pz * pz), along);
        }
    }
    say("PROBE t%d shooter at %.1f %.1f %.1f yaw %.2f want %.2f pitch %.2f arm %.2f %.2f buttons %u | target at %.1f %.1f %.1f health %d | shots %d | aim hits kind %u target %d dist %.1f",
        logs, a.position.x, a.position.y, a.position.z, a.view_axis, want_yaw, a.view_pitch, a.arm_axis, a.arm_pitch, a.buttons,
        b.position.x, b.position.y, b.position.z, (int)health.i, shots, hit.kind, hit.entity == target_human, hit.distance);
}

static SvResult SV_CALL event(SvOwner owner, const SvEvent *base)
{
    (void)owner;
    if (base->kind == SV_EVENT_SHOT && base->size == sizeof(SvGameEvent) && ((const SvGameEvent *)base)->player == shooter)
        ++shots;
    if (base->kind == SV_EVENT_TIMER && base->size >= sizeof(SvTimerEvent)) {
        const SvTimerEvent *timer = (const SvTimerEvent *)base;
        if (timer->id == TIMER_SETUP) {
            setup();
        } else if (timer->id == TIMER_LOG) {
            report();
            if (++logs < LOG_MAX)
                host->after(self, 50, TIMER_LOG);
            else
                control->request(self, SV_SERVER_STOP);
        }
    }
    return SV_OK;
}

static SvResult SV_CALL enable(const SvHost *api, SvOwner owner)
{
    const void *table = NULL;
    host = api;
    self = owner;
    if (api->get_api(owner, SV_API_GAME_READ, SV_GAME_READ_VERSION, &table) != SV_OK) return SV_FAILED;
    game = (const SvGameRead *)table;
    if (api->get_api(owner, SV_API_GAME_WRITE, SV_GAME_WRITE_VERSION, &table) != SV_OK) return SV_FAILED;
    change = (const SvGameWrite *)table;
    if (api->get_api(owner, SV_API_AI, SV_GAME_AI_VERSION, &table) != SV_OK) return SV_FAILED;
    ai = (const SvGameAi *)table;
    if (api->get_api(owner, SV_API_GAME_PROPS, SV_GAME_PROPS_VERSION, &table) != SV_OK) return SV_FAILED;
    props = (const SvGameProps *)table;
    if (api->get_api(owner, SV_API_SERVER_CONTROL, SV_SERVER_CONTROL_VERSION, &table) != SV_OK) return SV_FAILED;
    control = (const SvServerControl *)table;
    if (host->subscribe(owner, SV_EVENT_EXT_BIT(1) | SV_EVENT_SHOT, event) != SV_OK)
        return SV_FAILED;
    return host->after(owner, 200, TIMER_SETUP);
}

static void SV_CALL disable(SvOwner owner)
{
    (void)owner;
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "test.probe");
    strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    plugin->disable = disable;
    return SV_OK;
}
