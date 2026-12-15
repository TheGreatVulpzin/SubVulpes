#ifndef SV_PLUGIN_HOST_H
#define SV_PLUGIN_HOST_H

#include "sv_plugin.h"
#include "sv_game_events.h"

#define SV_CAP_READ (1u << 0)
#define SV_CAP_AI (1u << 2)
#define SV_CAP_NETWORK (1u << 12)
#define SV_CAP_SERVER_CONTROL (1u << 13)
#define SV_CAP_CONSOLE (1u << 14)
#define SV_CAP_PLAYER_INPUT (1u << 15)

#define SV_PLUGIN_MAX 32
#define SV_PLUGIN_COMMAND_MAX 128
#define SV_PLUGIN_DEP_MAX 8
#define SV_PLUGIN_REASON_SIZE 96

typedef enum {
    SV_MODULE_DISABLED, SV_MODULE_ACTIVE, SV_MODULE_FAILED, SV_MODULE_RESTART
} SvModuleState;

int sv_plugins_start(void);
void sv_plugins_stop(void);
void sv_plugins_tick(void);
/* Supplies the same seed that initializes the game generator, before the first world tick. */
void sv_plugins_seed(uint32_t seed);
int sv_plugins_failed(void);
SvResult sv_plugins_enable(const char *id);
SvResult sv_plugins_disable(const char *id);
void sv_plugins_list(void);
int sv_plugins_cli(int argc, char **argv);
void sv_plugins_native_bypass(int enabled);
int sv_plugins_command(uint64_t actor, const char *text);
void sv_control_start(void);
void sv_control_poll(void);
void sv_control_stop(void);

void sv_game_status(SvStatus *status);
int sv_game_start(void);
void sv_game_stop(void);
void sv_game_ready(void);
void sv_game_reset(void);
/* Consumes a request before any callbacks or simulation at the next server tick. */
int sv_game_take_reset(void);
uint32_t sv_game_control_poll(void);
int sv_game_control_stopping(void);
int sv_game_control_restarting(void);
/* Captures only replies of the command that the console API currently runs. */
int sv_plugins_console_reply(const char *text);
SvResult sv_game_api(uint32_t capability, uint32_t version, const void **api);
int sv_plugins_context(SvOwner owner);
int sv_plugins_has_capability(SvOwner owner, uint32_t mask);
/* Sets a function that the host calls with the owner of a plugin when that plugin stops, to give back what it changed. */
void sv_plugins_set_release(void (*hook)(SvOwner owner));
/* Sets a function that the host calls before the enable callback of a plugin. A result other than SV_OK refuses the start. */
void sv_plugins_set_open(SvResult (*hook)(SvOwner owner, const char *id));
/* Sets a function that the host calls at the start of each tick, before it delivers the queued events. */
void sv_plugins_set_poll(void (*hook)(void));
/* Like sv_plugins_context, and 0 while a plugin runs a decision inside the simulation. Every call that changes the game or
 * the host needs this one. */
int sv_plugins_write_context(SvOwner owner);
/* Gives a damage to the plugins that asked for SV_EVENT_DAMAGE. The result is the final amount: the amount of the event
 * when no plugin changes it, 0 when a plugin cancels it. A call off the server thread or from inside a plugin callback
 * returns the amount of the event. The plugins answer in load order. */
int sv_plugins_decide_damage(SvDamageEvent *event);
/* 1 when an active plugin asked for this kind of event and the call is on the server thread. */
int sv_plugins_wants(uint32_t kind);
/* The event queue (plugin_events.c). The core posts, and the host takes the records out at a safe point. */
void sv_events_post(uint32_t kind, uint32_t tick, SvEntity player, SvEntity human, SvEntity actor);
/* The same, with the fields of the events of the world: an item, an object and two numbers. */
void sv_events_post_ex(uint32_t kind, uint32_t tick, SvEntity player, SvEntity human, SvEntity actor, SvEntity item,
    SvEntity object, int32_t value, int32_t extra);
uint32_t sv_events_pending(void);
int sv_events_next(SvGameEvent *out);
void sv_events_clear(void);
/* Posts a copy of a whole event record of another type, such as the settings notice. The record must fit in an SvGameEvent.
 * The result is 0 when the queue is full. It is 1 when the record is queued, and also when no plugin wants the kind. */
int sv_events_post_record(const SvEvent *record);
/* Installs the hooks of the system areas (AI, missions, settings, engine). The server calls it once the world is ready. */
void sv_systems_install(void);
/* Gives a decision event to the active plugins that asked for its kind, in load order, with the full API. The first
 * plugin that answers SV_DENIED ends the call and the result is SV_DENIED. Any other answer than SV_OK or SV_DENIED is a
 * failure, and the plugin is disabled. The result is SV_OK when no plugin answers SV_DENIED, and also when the call is not
 * on the server thread, the host is not running or the call comes from inside a plugin callback.
 * CORE_COMMAND instead collects bounded decisions from all subscribers. Only decision can change.
 * Deny wins over allow, and allow wins over default. A callback error contributes no decision. */
SvResult sv_plugins_decide(const SvEvent *event);
int sv_game_actor_admin(uint64_t actor);
void sv_log(const char *fmt, ...);
void sv_warn(const char *fmt, ...);
void sv_error(const char *fmt, ...);
/* Sends a short text (at most 63 bytes) to one player, as a reply to a command. Actor 0 is the local operator and has none. */
void sv_game_tell(uint64_t actor, const char *text);

#endif
