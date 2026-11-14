/* A probe plugin: the street list, the street near the spawn, and a bot driver in a car, in the real server with no client.
 * tests/probe_run.ps1 builds it and runs the real server with it. The lines start with PROBE in the server log. It finds why street_list
 * answered SV_FAILED and why a driver was not ready. It is not part of ctest, because it needs the game data. */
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
#define TIMER_DRIVER 2u
#define TIMER_END 3u

static const SvHost *host;
static SvOwner self;
static const SvGameRead *game;
static const SvGameWrite *change;
static const SvGameAi *ai;
static const SvServerControl *control;
static SvEntity driver, driver_human, car;
static SvVector spawn;

static void say(const char *format, ...)
{
    char text[220];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    host->log(self, text);
}

static void streets(void)
{
    {
        /* A real crossing of the map: the street scan must find the lanes next to it. */
        SvAiRoad road = { sizeof road };
        SvAiIntersection crossing = { sizeof crossing };
        if (ai->road(self, 0, &road) == SV_OK && road.ends[0] >= 0 && ai->intersection(self, (uint32_t)road.ends[0], &crossing) == SV_OK) {
            SvAiStreetPosition list[SV_AI_STREET_LIST_MAX];
            uint32_t count = 0, i;
            SvResult r;
            for (i = 0; i < SV_AI_STREET_LIST_MAX; ++i)
                list[i].size = sizeof list[i];
            say("PROBE crossing of road 0 at %.1f %.1f %.1f", crossing.position.x, crossing.position.y, crossing.position.z);
            r = ai->street_list(self, crossing.position, 60.0f, NULL, list, SV_AI_STREET_LIST_MAX, &count);
            say("PROBE street_list at the crossing: result %d count %u", (int)r, count);
            for (i = 0; i < count && i < 3; ++i)
                say("PROBE   candidate road %u dir %d lane %d at %.1f %.1f %.1f", list[i].point.road, (int)list[i].point.direction,
                    (int)list[i].point.lane, list[i].position.x, list[i].position.y, list[i].position.z);
        }
    }
    SvAiStreetPosition list[SV_AI_STREET_LIST_MAX], near_street = { sizeof near_street };
    uint32_t count = 0, i;
    float radius;
    SvResult r;
    for (radius = 60.0f; radius <= 500.0f; radius += 220.0f) {
        for (i = 0; i < SV_AI_STREET_LIST_MAX; ++i)
            list[i].size = sizeof list[i];
        r = ai->street_list(self, spawn, radius, NULL, list, SV_AI_STREET_LIST_MAX, &count);
        say("PROBE street_list radius %.0f result %d count %u", radius, (int)r, count);
        if (r == SV_OK && count)
            say("PROBE   nearest on road %u lane %d at %.1f %.1f %.1f", list[0].point.road, list[0].point.lane, list[0].position.x,
                list[0].position.y, list[0].position.z);
    }
    {
        SvAiRoad road = { sizeof road };
        uint32_t k;
        int most = 0;
        if (ai->road(self, 0, &road) == SV_OK)
            say("PROBE the map has %u roads", road.count);
        for (k = 0; k < road.count && k < 600; ++k) {
            SvAiRoad each = { sizeof each };
            if (ai->road(self, k, &each) != SV_OK)
                continue;
            if (each.lanes[0] > most) most = each.lanes[0];
            if (each.lanes[1] > most) most = each.lanes[1];
            if (k < 8)
                say("PROBE road %u kind %d lanes %d %d ends %d %d", k, (int)each.kind, (int)each.lanes[0], (int)each.lanes[1], (int)each.ends[0], (int)each.ends[1]);
        }
        say("PROBE the most lanes on one side: %d", most);
    }
    r = ai->street_near(self, spawn, 200.0f, &near_street);
    say("PROBE street_near result %d", (int)r);
    if (r == SV_OK) {
        SvAiRoad road = { sizeof road };
        SvAiIntersection crossing = { sizeof crossing };
        r = ai->road(self, near_street.point.road, &road);
        say("PROBE road %u result %d ends %d %d", near_street.point.road, (int)r, (int)road.ends[0], (int)road.ends[1]);
        if (r == SV_OK && road.ends[near_street.point.direction ^ 1] >= 0) {
            r = ai->intersection(self, (uint32_t)road.ends[near_street.point.direction ^ 1], &crossing);
            say("PROBE intersection result %d roads %d %d %d %d", (int)r, (int)crossing.roads[0], (int)crossing.roads[1], (int)crossing.roads[2],
                (int)crossing.roads[3]);
        }
    }
}

static void setup(void)
{
    SvWorldState world = { sizeof world };
    SvResult r = game->world(self, &world);
    spawn = world.spawn;
    say("PROBE spawn %.1f %.1f %.1f", spawn.x, spawn.y, spawn.z);
    streets();
    /* A car with a bot driver, as the test room makes it. */
    r = change->object_create(self, 0, (SvVector){ spawn.x + 14.0f, spawn.y + 1.0f, spawn.z }, 0.0f, 1, &car);
    say("PROBE car %d", (int)r);
    r = change->npc_create(self, (SvVector){ spawn.x + 14.0f, spawn.y + 1.0f, spawn.z + 3.0f }, 0.0f, "Driver", &driver, &driver_human);
    say("PROBE driver %d", (int)r);
    r = change->vehicle_enter(self, driver_human, car, 0);
    say("PROBE enter %d", (int)r);
    r = ai->chase_mode(self, driver, 1);
    say("PROBE chase_mode right after the enter: %d (2 means the driver is not seated yet)", (int)r);
    host->after(self, 8, TIMER_DRIVER);
}

static void later(void)
{
    SvResult r = ai->chase_mode(self, driver, 1);
    say("PROBE chase_mode after 8 ticks: %d", (int)r);
    r = ai->driver_speed(self, driver, 0.5f);
    say("PROBE driver_speed after 8 ticks: %d", (int)r);
    r = ai->chase_effects(self, driver, 0);
    say("PROBE chase_effects after 8 ticks: %d", (int)r);
    host->after(self, 20, TIMER_END);
}

static SvResult SV_CALL event(SvOwner owner, const SvEvent *base)
{
    (void)owner;
    if (base->kind == SV_EVENT_TIMER && base->size >= sizeof(SvTimerEvent)) {
        const SvTimerEvent *timer = (const SvTimerEvent *)base;
        if (timer->id == TIMER_SETUP)
            setup();
        else if (timer->id == TIMER_DRIVER)
            later();
        else if (timer->id == TIMER_END)
            control->request(self, SV_SERVER_STOP);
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
    if (api->get_api(owner, SV_API_SERVER_CONTROL, SV_SERVER_CONTROL_VERSION, &table) != SV_OK) return SV_FAILED;
    control = (const SvServerControl *)table;
    if (host->subscribe(owner, SV_EVENT_EXT_BIT(1), event) != SV_OK)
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
