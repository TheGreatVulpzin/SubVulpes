#include "plugin_host.h"
#include "plugin_train.h"
#include "plugin_entities.h"
#include "plugin_game_internal.h"
#include "plugin_props.h"
#include "plugin_made.h"
#include "plugin_level.h"
#include "plugin_actions.h"
#include "sv_game_ai.h"
#include "sv_game_engine.h"
#include "sv_game_mission.h"
#include "sv_game_settings.h"
#include "sv_game_shop.h"
#include "sv_game_storage.h"
#include "plugin_game_events.h"
#include "events.h"
#include "sr_runtime.h"
#include "sr_server.h"
#include "sv_server.h"
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static int ready, reset_pending;
static uint64_t reset_sequence;
static uint32_t control_pending;
static SvOwner control_owner;
static int control_stopping, control_restarting;

/* Gives back what a plugin changed, and ends what it made, when that plugin stops. */
static void release(SvOwner owner)
{
    sv_level_release(owner);
    if (control_owner == owner) {
        control_pending = 0;
        control_owner = 0;
    }
    sv_props_release(owner);
    sv_made_release(owner);
    sv_ai_release_owner(owner);
    sv_input_lock_release(owner);
    sv_input_override_release(owner);
    sv_voice_release(owner);
    sv_train_release(owner);
    sv_engine_release_owner(owner);
    sv_mission_release_owner(owner);
    sv_storage_release_owner(owner);
}

/* The private storage of a plugin lives in user/plugins/ID. A plugin that cannot open it does not start. */
static SvResult open_storage(SvOwner owner, const char *id)
{
    return sv_storage_open(owner, id, "user/plugins");
}

/* The host calls this at the start of each tick, outside the simulation. */
static void poll(void)
{
    sv_game_event_poll();
    sv_shop_poll();
    sv_actions_poll();
}

/* The system areas that need a hook in the game. The server calls this once the world is ready. */
static int post_setting(const SvSettingEvent *event)
{
    return sv_events_post_record(&event->base);
}

void sv_systems_install(void)
{
    sv_ai_install();
    sv_mission_install();
    if (!sv_settings_install(SV_EVENT_SETTING, post_setting))
        sv_error("[Plugins] Can't set up the core settings system");
    if (!sv_engine_install(SV_ENGINE_OWNER_CLEANUP | SV_ENGINE_GLOBAL_CONSUMERS))
        sv_error("[Plugins] Can't set up the engine parameters system");
    /* The phone decisions wait for the next tick (sv_shop_poll), and the two purchase functions check their slots first. */
    if (!sv_shop_install(sv_plugins_decide, sv_plugins_write_context, SV_EVENT_PHONE_DIGIT, SV_EVENT_PHONE_CALL,
            SV_SHOP_SAFE_DECISIONS | SV_SHOP_SAFE_PURCHASES))
        sv_error("[Plugins] Can't set up the shop hook system");
}

int sv_game_start(void)
{
    ready = reset_pending = 0;
    control_pending = control_owner = 0;
    control_stopping = control_restarting = 0;
    sv_actions_clear();
    sv_made_clear();
    sv_level_clear();
    sv_plugins_set_release(release);
    sv_plugins_set_open(open_storage);
    sv_plugins_set_poll(poll);
    sv_game_event_poll_reset();
    if (!sv_entities_start())
        return 0;
    if (!sv_network_start()) {
        sv_entities_stop();
        return 0;
    }
    return 1;
}

void sv_game_stop(void)
{
    ready = reset_pending = 0;
    control_pending = control_owner = 0;
    control_stopping = control_restarting = 0;
    sv_actions_clear();
    sv_entities_stop();
    sv_network_stop();
}

void sv_game_ready(void) { ready = 1; }
void sv_game_reset(void) { ++reset_sequence; reset_pending = 0; sv_actions_clear(); }

SvResult SV_CALL sv_game_request_reset(SvOwner owner)
{
    if (!sv_plugins_write_context(owner) || !ready || reset_pending)
        return SV_STATE;
    reset_pending = 1;
    return SV_OK;
}

int sv_game_take_reset(void)
{
    int pending = reset_pending;
    reset_pending = 0;
    return ready && pending;
}
int sv_game_is_ready(void) { return ready; }
uint64_t sv_game_reset_sequence(void) { return reset_sequence; }

static SvResult SV_CALL request_control(SvOwner owner, uint32_t request)
{
    if (!sv_plugins_write_context(owner) || !ready || control_stopping)
        return SV_STATE;
    if (!sv_plugins_has_capability(owner, SV_CAP_SERVER_CONTROL))
        return SV_DENIED;
    if (request < SV_SERVER_SAVE || request > SV_SERVER_RESTART)
        return SV_INVALID;
    if (control_pending)
        return SV_STATE;
    control_pending = request;
    control_owner = owner;
    return SV_OK;
}

uint32_t sv_game_control_poll(void)
{
    uint32_t request = control_pending;
    control_pending = control_owner = 0;
    if (!ready)
        return 0;
    if (request == SV_SERVER_SAVE) {
        if (sv_accounts_save())
            sv_log("Accounts saved");
        else
            sv_error("Can't save the accounts");
    } else if (request == SV_SERVER_STOP)
        control_stopping = 1;
    else if (request == SV_SERVER_RESTART) {
        control_stopping = control_restarting = 1;
        sv_log("Server restart requested");
    }
    return request;
}

int sv_game_control_stopping(void) { return control_stopping; }
int sv_game_control_restarting(void) { return control_restarting; }

static const SvServerControl server_control = {
    sizeof(SvServerControl), SV_SERVER_CONTROL_VERSION, request_control
};

/* Each capability has an id, an accepted version range and its current table. */
typedef struct {
    uint32_t capability, version, minimum;
    const void *table;
} Capability;

static const Capability capabilities[] = {
    { SV_API_GAME_READ, SV_GAME_READ_VERSION, 1u, &sv_game_read },
    { SV_API_GAME_WRITE, SV_GAME_WRITE_VERSION, 1u, &sv_game_write },
    { SV_API_AI, SV_GAME_AI_VERSION, 2u, &sv_game_ai },
    { SV_API_ECONOMY, SV_GAME_ECONOMY_VERSION, 1u, &sv_game_economy },
    { SV_API_MISSION, SV_GAME_MISSION_VERSION, 1u, &sv_game_mission },
    { SV_API_SETTINGS, SV_GAME_SETTINGS_VERSION, 1u, &sv_game_settings },
    { SV_API_STORAGE, SV_GAME_STORAGE_VERSION, 1u, &sv_game_storage },
    { SV_API_ENGINE, SV_GAME_ENGINE_VERSION, 1u, &sv_game_engine },
    { SV_API_SHOP, SV_GAME_SHOP_VERSION, 1u, &sv_game_shop },
    { SV_API_GAME_PROPS, SV_GAME_PROPS_VERSION, 1u, &sv_game_props },
    { SV_API_SERVER_CONTROL, SV_SERVER_CONTROL_VERSION, 1u, &server_control },
};

SvResult sv_game_api(uint32_t capability, uint32_t version, const void **api)
{
    size_t i;
    for (i = 0; i < sizeof capabilities / sizeof capabilities[0]; ++i) {
        if (capabilities[i].capability != capability)
            continue;
        if (!SV_VERSION_ACCEPTED(version, capabilities[i].minimum, capabilities[i].version))
            return SV_INCOMPATIBLE;
        *api = capabilities[i].table;
        return SV_OK;
    }
    return SV_NOT_FOUND;
}

void sv_game_status(SvStatus *status)
{
    uint32_t i;
    static DWORD first;
    if (!first)
        first = GetTickCount();
    status->size = sizeof *status;
    status->tick = (uint32_t)sr_game.ticks;
    status->players = status->bots = 0;
    status->uptime_ms = GetTickCount() - first;
    for (i = 0; i < SR_MAX_PLAYER; ++i)
        if (sr_players[i].active)
            sr_players[i].is_bot ? ++status->bots : ++status->players;
}

/* An actor is the reference of the player who typed the command. Administration is the flag that
 * /admin sets, so a plugin command with the admin level follows the inherited password login. */
/* A reply to a player: a message of the admin kind, as the replies of the chat commands. */
void sv_game_tell(uint64_t actor, const char *text)
{
    if (!actor && sv_plugins_console_reply(text))
        return;
    int32_t index = sv_entity_resolve(SV_ENTITY_PLAYER, actor);
    if (index >= 0 && text && strlen(text) <= 63)
        createevent_message_to(4, text, index);
}

int sv_game_actor_admin(uint64_t actor)
{
    int32_t index = sv_entity_resolve(SV_ENTITY_PLAYER, actor);
    return index >= 0 && sr_players[index].is_admin != 0;
}
