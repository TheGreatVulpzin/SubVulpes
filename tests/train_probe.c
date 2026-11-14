/* A probe plugin: a train that a plugin makes, in the real server with no client. It logs, every second, whether the server still has the
 * locomotive, where it is, its speed, the track pieces and the derailment reads. tests/probe_run.ps1 builds it and runs the real server
 * with it. The lines start with PROBE in the server log. It tells whether a made train lives in the server, so a train that the client
 * does not show is not a server problem. It is not part of ctest, because it needs the game data. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_game_events.h"
#include "sv_game_read.h"
#include "sv_game_write.h"
#include "sv_game_props.h"
#include "sv_server.h"
#include "sv_plugins_api.h"

#define TIMER_SETUP 1u
#define TIMER_LOG 2u
#define LOG_MAX 14

static const SvHost *host;
static SvOwner self;
static const SvGameRead *game;
static const SvGameWrite *change;
static const SvGameProps *props;
static const SvServerControl *control;
static SvEntity train;
static int logs;

static void say(const char *format, ...)
{
    char text[220];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof text, format, list);
    va_end(list);
    host->log(self, text);
}

static int read_int(const char *name, SvEntity entity)
{
    uint32_t id = 0;
    SvValue value;
    value.i = -1;
    if (props->find(self, name, &id) == SV_OK)
        props->get(self, id, entity, 0, &value);
    return (int)value.i;
}

/* Every locomotive: where it is, which way it faces (rot[2]) and how it moves. The two trains of the game show the right turn for a start. */
static void list_trains(const char *when)
{
    SvEntity page[64];
    SvObjectState o = { sizeof o };
    uint32_t cursor = 0, count, next, i;
    while (cursor < 1024) {
        if (game->entities(self, SV_ENTITY_OBJECT, cursor, page, 64, &count, &next) != SV_OK)
            return;
        for (i = 0; i < count; ++i) {
            o.size = sizeof o;
            if (game->object(self, page[i], &o) == SV_OK && o.type == 12)
                say("PROBE %s: locomotive %s at %.1f %.1f %.1f rot2 %.2f %.2f %.2f vel %.3f %.3f %.3f goes to %d on piece %d", when,
                    page[i] == train ? "(mine)" : "(game)", o.position.x, o.position.y, o.position.z, o.rotation[2].x, o.rotation[2].y,
                    o.rotation[2].z, o.velocity.x, o.velocity.y, o.velocity.z, read_int("train.track_target", page[i]),
                    read_int("train.track_last", page[i]));
        }
        if (next <= cursor)
            break;
        cursor = next;
    }
}

static void report(void)
{
    SvObjectState o = { sizeof o };
    SvResult r = game->object(self, train, &o);
    if (r != SV_OK) {
        say("PROBE t%d the server has no train: %d", logs, (int)r);
        return;
    }
    say("PROBE t%d train at %.1f %.1f %.1f speed %.3f up %.2f | goes to %d, on piece %d, waited %d, off the track %d ticks, derailed %d", logs,
        o.position.x, o.position.y, o.position.z, sqrt((double)o.velocity.x * o.velocity.x + (double)o.velocity.y * o.velocity.y +
        (double)o.velocity.z * o.velocity.z), o.rotation[1].y, read_int("train.track_target", train), read_int("train.track_last", train),
        read_int("train.stop_ticks", train), read_int("train.off_track_ticks", train), read_int("train.derailed", train));
}

static SvResult SV_CALL event(SvOwner owner, const SvEvent *base)
{
    (void)owner;
    if (base->kind == SV_EVENT_OBJECT_GONE)
        say("PROBE the game removed a vehicle (object gone event)");
    if (base->kind == SV_EVENT_TIMER && base->size >= sizeof(SvTimerEvent)) {
        const SvTimerEvent *timer = (const SvTimerEvent *)base;
        if (timer->id == TIMER_SETUP) {
            SvResult r = change->train_create(self, getenv("SV_PROBE_PIECE") ? (uint32_t)atoi(getenv("SV_PROBE_PIECE")) : 40u, SV_TRAIN_STATION_A, &train);
            say("PROBE train_create %d", (int)r);
            list_trains("at the start");
            host->after(self, 32, TIMER_LOG);
        } else if (timer->id == TIMER_LOG) {
            report();
            if (logs == 2)
                list_trains("after 3 seconds");
            if (++logs < LOG_MAX)
                host->after(self, 96, TIMER_LOG);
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
    if (api->get_api(owner, SV_API_GAME_PROPS, SV_GAME_PROPS_VERSION, &table) != SV_OK) return SV_FAILED;
    props = (const SvGameProps *)table;
    if (api->get_api(owner, SV_API_SERVER_CONTROL, SV_SERVER_CONTROL_VERSION, &table) != SV_OK) return SV_FAILED;
    control = (const SvServerControl *)table;
    if (host->subscribe(owner, SV_EVENT_EXT_BIT(1) | SV_EVENT_OBJECT_GONE, event) != SV_OK)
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
