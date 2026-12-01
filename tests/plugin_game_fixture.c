#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "sv_game_read.h"
SvResult infra_plugin_enable(const SvHost *host, SvOwner owner);
SvResult infra_plugin_simulation(SvOwner owner);
#include "sv_game_write.h"
#include "sv_game_props.h"
#include "sv_game_events.h"
#include "sv_plugins_api.h"

static const SvHost *host;
static const SvGameRead *game;
static const SvGameWrite *change;
static const SvGameProps *props;
static uint32_t pid_godmode, pid_admin, pid_team, pid_health, pid_bleeding, pid_stun, pid_protect, pid_bone_velocity,
    pid_object_velocity;
static SvOwner plugin_owner;
static SvEntity player, human, item, object, account;
static uint32_t stage, account_saves;
static uint32_t core_mode, login_denied, login_seen;
static char expected_name[64], expected_builtin[16];
static uint32_t random_index, timer_once, timer_repeat, timer_rearm, timer_ticks;
static int timers_armed;
static SvResult SV_CALL tick(SvOwner owner, const SvEvent *event);
#define FIXTURE_EVENTS (SV_EVENT_EXT_BIT(0) | SV_EVENT_EXT_BIT(1) | SV_EVENT_EXT_BIT(2) | \
    SV_EVENT_EXT_BIT(3) | SV_EVENT_EXT_BIT(4) | SV_EVENT_EXT_BIT(31) | \
    SV_EVENT_TICK | SV_EVENT_LOST | SV_EVENT_SPAWN | SV_EVENT_DEATH | SV_EVENT_LEAVE | \
    SV_EVENT_CHAT | SV_EVENT_JOIN | SV_EVENT_DAMAGE | SV_EVENT_ROUND | SV_EVENT_VEHICLE | SV_EVENT_SHOT | \
    SV_EVENT_OBJECT_GONE | SV_EVENT_ITEM)
static SvEntity saved_account;
static uint32_t saved_reason;
static uint64_t reset_sequence;
static int runtime_probe, network_allowed;
static uint32_t network_address_id, network_prefix_id;
/* What the fixture saw of the game events. */
static uint32_t seen_spawn, seen_death, seen_leave, seen_lost, seen_other, spawn_before_lost, seen_n, seen_ticks[8];
static int ref_ok[8];
static uint32_t seen_chat, seen_chat_denied, seen_join;
static char last_chat[64];
static int chat_player_ok;
/* What the fixture saw of the notice events of the world. */
static uint32_t seen_round, last_round_state, last_round_number, seen_vehicle_in, seen_vehicle_out, seen_shot, seen_gone,
    seen_item_in, seen_item_out;
static int vehicle_refs_ok = 1, shot_ok, gone_color_ok, gone_stale = 1;
/* What the fixture saw of the damage decisions: the amounts that the test program sends, in order, and the checks that run
 * inside the callback. */
static uint32_t damage_log_n, damage_log_source[8], damage_log_amount[8];
static int damage_refs_ok = 1, damage_guard_ok;

#define CHECK(test) do { if (!(test)) { \
    char text[160]; \
    snprintf(text, sizeof text, "Read API fixture failed at line %d.", __LINE__); \
    host->log(owner, text); return SV_FAILED; \
} } while (0)

static DWORD WINAPI wrong_thread(void *argument)
{
    SvWorldState state = { sizeof state };
    const void *table = NULL;
    (void)argument;
    return game->world(plugin_owner, &state) == SV_STATE &&
        host->get_api(plugin_owner, SV_API_GAME_READ, SV_GAME_READ_VERSION, &table) == SV_STATE ? 0 : 1;
}

static SvResult SV_CALL core_check(SvOwner owner, uint64_t actor, const char *arguments)
{
    const uint8_t ip[4] = { 1, 2, 3, 4 };
    uint32_t count = 999;
    (void)actor;
    if (!strcmp(arguments, "allow")) core_mode = SV_COMMAND_ALLOW;
    else if (!strcmp(arguments, "deny")) core_mode = SV_COMMAND_DENY;
    else if (!strcmp(arguments, "default")) core_mode = SV_COMMAND_DEFAULT;
    else if (!strcmp(arguments, "login deny")) login_denied = 1;
    else if (!strcmp(arguments, "login allow")) login_denied = 0;
    else if (!strcmp(arguments, "success")) { CHECK(login_seen == 1); }
    else if (!strncmp(arguments, "expect ", 7)) {
        CHECK(sscanf(arguments + 7, "%63s %15s", expected_name, expected_builtin) == 2);
        if (!strcmp(expected_builtin, "empty")) expected_builtin[0] = 0;
    } else if (!strcmp(arguments, "expected")) { CHECK(!expected_name[0]); }
    else if (!strncmp(arguments, "kicked", 6)) {
        SvResult result = change->kicked_count(owner, &count);
        if (!network_allowed) {
            CHECK(result == SV_DENIED && count == 999);
            CHECK(change->kicked_remove(owner, ip) == SV_DENIED && change->kicked_clear(owner) == SV_DENIED);
        } else if (!strcmp(arguments, "kicked bad")) {
            CHECK(result == SV_FAILED && count == 999);
            CHECK(change->kicked_remove(owner, ip) == SV_FAILED && change->kicked_clear(owner) == SV_FAILED);
        } else {
            CHECK(result == SV_OK && count == 4);
            CHECK(change->kicked_count(owner, NULL) == SV_INVALID);
            CHECK(change->kicked_remove(owner, NULL) == SV_INVALID);
            CHECK(change->kicked_remove(owner, ip) == SV_OK);
            CHECK(change->kicked_count(owner, &count) == SV_OK && count == 2);
            CHECK(change->kicked_remove(owner, ip) == SV_NOT_FOUND);
            CHECK(change->kicked_clear(owner) == SV_OK);
            CHECK(change->kicked_count(owner, &count) == SV_OK && count == 0);
        }
    } else return SV_INVALID;
    return SV_OK;
}

/* A chat command logs its name and text. The actor is never zero, since zero is the local operator. */
static SvResult report(SvOwner owner, const char *name, uint64_t actor, const char *arguments)
{
    char text[128];
    if (!actor)
        return SV_DENIED;
    snprintf(text, sizeof text, "COMMAND %s %s", name, arguments);
    return host->log(owner, text);
}

static SvResult SV_CALL echo_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    return report(owner, "echo", actor, arguments);
}

static SvResult SV_CALL secret_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    return report(owner, "secret", actor, arguments);
}

static SvResult SV_CALL localonly_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    return report(owner, "localonly", actor, arguments);
}

/* The test program leaves too few bonds for a human, then runs this command. A bot must not stay behind. */
static SvResult SV_CALL npclimit_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    SvEntity page[SV_ENTITY_PAGE_MAX], none_player = 0, none_human = 0;
    const SvVector at = { 10.0f, 20.0f, 30.0f };
    uint32_t before = 0, after = 0, next = 0;
    (void)actor;
    (void)arguments;
    if (game->entities(owner, SV_ENTITY_PLAYER, 0, page, SV_ENTITY_PAGE_MAX, &before, &next) != SV_OK ||
        change->npc_create(owner, at, 0.0f, NULL, &none_player, &none_human) != SV_LIMIT || none_player || none_human ||
        game->entities(owner, SV_ENTITY_PLAYER, 0, page, SV_ENTITY_PAGE_MAX, &after, &next) != SV_OK || before != after)
        return host->log(owner, "NPC_LIMIT_FAILURE");
    return host->log(owner, "NPC_LIMIT_PASS");
}

/* The test program checks after the stop what the host did with the things that this command made. */
static SvResult SV_CALL made_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    const SvVector item_at = { 3333.0f, 5.0f, 3333.0f }, kept_at = { 3335.0f, 5.0f, 3333.0f };
    const SvVector car_at = { 3400.0f, 5.0f, 3400.0f }, kept_car_at = { 3500.0f, 5.0f, 3500.0f }, npc_at = { 3450.0f, 5.0f, 3450.0f };
    SvEntity made_item = 0, kept_item = 0, car = 0, kept_car = 0, bot = 0, bot_human = 0;
    (void)actor;
    (void)arguments;
    if (change->item_create(owner, 12, item_at, &made_item) != SV_OK || change->item_create(owner, 12, kept_at, &kept_item) != SV_OK ||
        change->object_create(owner, 0, car_at, 0.0f, 4, &car) != SV_OK ||
        change->object_create(owner, 0, kept_car_at, 0.0f, 3, &kept_car) != SV_OK ||
        change->npc_create(owner, npc_at, 0.0f, "Mado", &bot, &bot_human) != SV_OK)
        return host->log(owner, "MADE_FAILURE create");
    /* A thing that the plugin did not make, an empty reference, a human of a bot, then a thing of the plugin twice. */
    if (change->disown(owner, human) != SV_NOT_FOUND || change->disown(owner, 0) != SV_NOT_FOUND ||
        change->disown(owner, bot_human) != SV_NOT_FOUND || change->disown(owner, kept_item) != SV_OK ||
        change->disown(owner, kept_item) != SV_NOT_FOUND || change->disown(owner, kept_car) != SV_OK)
        return host->log(owner, "MADE_FAILURE disown");
    return host->log(owner, "MADE_PASS");
}

/* A thing made after the pools of the game reset. The host must still end it when the plugin stops. */
static SvResult SV_CALL madelate_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    const SvVector at = { 3700.0f, 5.0f, 3700.0f };
    SvEntity late = 0;
    (void)actor;
    (void)arguments;
    return host->log(owner, change->item_create(owner, 12, at, &late) == SV_OK ? "MADE_LATE_PASS" : "MADE_LATE_FAILURE");
}

/* The test program sets a mark in the shared hit record of the game, then runs this command. The queries must put it back. */
static SvResult SV_CALL linemark_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    const SvVector from = { 600.0f, 10.0f, 600.0f }, to = { 600.0f, -10.0f, 600.0f };
    SvLineHit hit = { sizeof hit };
    (void)actor;
    (void)arguments;
    if (game->line(owner, from, to, SV_LINE_ALL, 0, &hit) != SV_OK || hit.kind != SV_HIT_LEVEL ||
        game->aim(owner, human, 10.0f, SV_LINE_ALL, &hit) != SV_OK)
        return host->log(owner, "LINE_MARK_FAILURE");
    return host->log(owner, "LINE_MARK_PASS");
}

/* The ids of the properties. The first call that can find them runs in a tick, when the world is ready. */
static int find_props(SvOwner owner)
{
    return props->find(owner, "player.godmode", &pid_godmode) == SV_OK && props->find(owner, "player.admin", &pid_admin) == SV_OK &&
        props->find(owner, "player.team", &pid_team) == SV_OK && props->find(owner, "human.health", &pid_health) == SV_OK &&
        props->find(owner, "human.bleeding", &pid_bleeding) == SV_OK && props->find(owner, "human.stun", &pid_stun) == SV_OK &&
        props->find(owner, "human.protect", &pid_protect) == SV_OK &&
        props->find(owner, "human.bone_velocity", &pid_bone_velocity) == SV_OK &&
        props->find(owner, "object.velocity", &pid_object_velocity) == SV_OK;
}

static SvResult put(SvOwner owner, uint32_t id, SvEntity entity, int32_t value)
{
    SvValue v = { 0 };
    v.i = value;
    return props->set(owner, id, entity, 0, v);
}

static SvResult push_to(SvOwner owner, uint32_t id, SvEntity entity, uint32_t slot, SvVector change_by)
{
    SvValue v;
    v.v = change_by;
    return props->add(owner, id, entity, slot, v);
}

static int get_int(SvOwner owner, uint32_t id, SvEntity entity, int32_t *value)
{
    SvValue v;
    if (props->get(owner, id, entity, 0, &v) != SV_OK)
        return 0;
    *value = v.i;
    return 1;
}

static DWORD WINAPI write_wrong_thread(void *argument)
{
    (void)argument;
    return change->message(plugin_owner, SV_MESSAGE_SERVER, "wrong thread") == SV_STATE &&
        put(plugin_owner, pid_health, human, 50) == SV_STATE ? 0 : 1;
}

static SvEntity first(SvOwner owner, uint32_t kind)
{
    SvEntity entity = 0;
    uint32_t count = 0, next = 0;
    return game->entities(owner, kind, 0, &entity, 1, &count, &next) == SV_OK && count == 1 ? entity : 0;
}

static SvResult initial_reads(SvOwner owner)
{
    SvPlayerState p = { sizeof p };
    SvHumanState h = { sizeof h };
    SvItemState it = { sizeof it };
    SvObjectState o = { sizeof o };
    SvAccountState a = { sizeof a };
    SvBoneState bone = { sizeof bone };
    SvInventoryState inventory = { sizeof inventory };
    SvWorldState world = { sizeof world };
    char news[SV_HEADLINE_BUFFER];
    struct { SvPlayerState state; uint32_t tail[4]; } larger;
    SvEntity page[2] = {0, 0};
    uint32_t count = 777, next = 888;
    HANDLE thread;
    DWORD code;
    player = first(owner, SV_ENTITY_PLAYER); human = first(owner, SV_ENTITY_HUMAN);
    item = first(owner, SV_ENTITY_ITEM); object = first(owner, SV_ENTITY_OBJECT);
    account = first(owner, SV_ENTITY_ACCOUNT);
    CHECK(player && human && item && object && account);
    CHECK(game->player(owner, player, &p) == SV_OK);
    CHECK(p.money == 4242 && p.name[30] == 'P' && p.name[31] == 0);
    CHECK(p.human == human && p.account == account);
    memset(&larger, 0xa5, sizeof larger);
    larger.state.size = sizeof larger;
    CHECK(game->player(owner, player, &larger.state) == SV_OK);
    CHECK(larger.tail[0] == 0xa5a5a5a5u && larger.tail[3] == 0xa5a5a5a5u);
    p.money = -100;
    CHECK(game->player(owner, player, &p) == SV_OK && p.money == 4242);
    CHECK(game->human(owner, human, &h) == SV_OK && h.health == 37);
    CHECK(h.player == player && h.account == account && h.vehicle == object);
    CHECK(game->item(owner, item, &it) == SV_OK && it.parent_human == human);
    CHECK(game->object(owner, object, &o) == SV_OK && o.driver == player);
    CHECK(o.seat_count == 1 && o.occupants[0] == human && !o.occupants[1] && !o.occupants[7]);
    CHECK(game->account(owner, account, &a) == SV_OK && a.money == 1000);
    {
        uint32_t number = 99;
        CHECK(game->account_number(owner, account, &number) == SV_OK && number == 0);
        number = 99;
        CHECK(game->account_number(owner, account, NULL) == SV_INVALID);
        CHECK(game->account_number(owner, player, &number) == SV_NOT_FOUND && number == 99);
        CHECK(game->account_number(owner + 1, account, &number) == SV_STATE && number == 99);
    }
    CHECK(game->bone(owner, human, 14, &bone) == SV_OK && bone.bone == 14);
    CHECK(game->bone(owner, human, 15, &bone) == SV_INVALID);
    CHECK(game->inventory(owner, human, 0, &inventory) == SV_OK);
    CHECK(inventory.count == 1 && inventory.items[0] == item && inventory.items[1] == 0);
    CHECK(game->inventory(owner, human, 8, &inventory) == SV_INVALID);
    CHECK(game->world(owner, &world) == SV_OK && world.world_clock_raw == 123456);
    CHECK(world.max_players == 128 && world.item_type_count == 27 && world.object_type_count == 14);
    /* The test program put three news lines in the game: "first", "second" and "third". */
    CHECK(world.headline_count == 3);
    CHECK(game->headline(owner, 0, news, SV_HEADLINE_BUFFER) == SV_OK && !strcmp(news, "first"));
    CHECK(game->headline(owner, 2, news, SV_HEADLINE_BUFFER) == SV_OK && !strcmp(news, "third"));
    CHECK(game->headline(owner, 3, news, SV_HEADLINE_BUFFER) == SV_NOT_FOUND && game->headline(owner, 1024, news, SV_HEADLINE_BUFFER) == SV_NOT_FOUND);
    CHECK(game->headline(owner, UINT32_MAX, news, SV_HEADLINE_BUFFER) == SV_NOT_FOUND);
    CHECK(game->headline(owner, 0, news, SV_HEADLINE_BUFFER - 1) == SV_INVALID && game->headline(owner, 0, NULL, SV_HEADLINE_BUFFER) == SV_INVALID);
    CHECK(game->headline(owner + 1, 0, news, SV_HEADLINE_BUFFER) == SV_STATE);
    reset_sequence = world.reset_sequence;
    CHECK(game->entities(owner, SV_ENTITY_PLAYER, 0, page, 2, &count, &next) == SV_OK);
    CHECK(count == 1 && page[0] == player && next == 256);
    CHECK(game->entities(owner, SV_ENTITY_PLAYER, next, page, 2, &count, &next) == SV_OK && count == 0);
    count = 777; next = 888;
    CHECK(game->entities(owner, 0, 0, page, 2, &count, &next) == SV_INVALID);
    CHECK(count == 777 && next == 888);
    CHECK(game->entities(owner, SV_ENTITY_PLAYER, 257, page, 2, &count, &next) == SV_INVALID);
    CHECK(game->entities(owner, SV_ENTITY_PLAYER, 0, page, 257, &count, &next) == SV_INVALID);
    CHECK(game->entities(owner, SV_ENTITY_PLAYER, 0, NULL, 1, &count, &next) == SV_INVALID);
    CHECK(game->player(owner + 1, player, &p) == SV_STATE);
    CHECK(game->player(owner, human, &p) == SV_NOT_FOUND);
    CHECK(game->player(owner, 0, &p) == SV_NOT_FOUND);
    CHECK(game->player(owner, player, NULL) == SV_INVALID);
    p.size = sizeof p - 1; p.money = -789;
    CHECK(game->player(owner, player, &p) == SV_INVALID && p.money == -789);
    thread = CreateThread(NULL, 0, wrong_thread, NULL, 0, NULL);
    CHECK(thread != NULL);
    CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(thread, &code));
    CloseHandle(thread);
    CHECK(code == 0);
    /* The human sits in a vehicle in this tick, so a teleport must refuse and change nothing. */
    CHECK(change->teleport(owner, human, (SvVector){ 1.0f, 2.0f, 3.0f }) == SV_STATE);
    CHECK(game->human(owner, human, &h) == SV_OK && h.position.x != 1.0f);
    return SV_OK;
}

/* The admin flag, the team, the looks and the private message. Returns 1 when all checks pass. */
static int change_player_fields(SvOwner owner)
{
    static const int32_t highest[SV_LOOK_COUNT] = { 2, 7, 3, 1, 1 };
    const int32_t looks[SV_LOOK_COUNT] = { 2, 5, 3, 1, 1 };
    int32_t bad[SV_LOOK_COUNT];
    SvPlayerState ps = { sizeof ps };
    SvHumanState hs = { sizeof hs };
    SvEntity page[2] = { 0, 0 };
    uint32_t count = 0, next = 0, i;
    if (game->entities(owner, SV_ENTITY_PLAYER, 0, page, 2, &count, &next) != SV_OK || count != 2 || page[0] != player)
        return 0;
    if (put(owner, pid_admin, player, 2) != SV_INVALID || put(owner, pid_admin, page[1], 1) != SV_INVALID ||
        put(owner, pid_admin, human, 1) != SV_NOT_FOUND || put(owner, pid_admin, player, 1) != SV_OK ||
        game->player(owner, player, &ps) != SV_OK || ps.is_admin != 1)
        return 0;
    if (put(owner, pid_team, player, 8) != SV_INVALID || put(owner, pid_team, player, -1) != SV_INVALID ||
        put(owner, pid_team, human, 2) != SV_NOT_FOUND || put(owner, pid_team, player, 3) != SV_OK ||
        game->player(owner, player, &ps) != SV_OK || ps.team != 3 || game->human(owner, human, &hs) != SV_OK ||
        hs.team != 3)
        return 0;
    if (change->set_looks(owner, player, NULL) != SV_INVALID || change->set_looks(owner, human, looks) != SV_NOT_FOUND)
        return 0;
    for (i = 0; i < SV_LOOK_COUNT; ++i) {
        memcpy(bad, looks, sizeof bad);
        bad[i] = highest[i] + 1;
        if (change->set_looks(owner, player, bad) != SV_INVALID)
            return 0;
        bad[i] = -1;
        if (change->set_looks(owner, player, bad) != SV_INVALID)
            return 0;
    }
    if (change->set_looks(owner, player, looks) != SV_OK || game->player(owner, player, &ps) != SV_OK ||
        game->human(owner, human, &hs) != SV_OK)
        return 0;
    for (i = 0; i < SV_LOOK_COUNT; ++i)
        if (ps.looks[i] != looks[i] || hs.looks[i] != looks[i])
            return 0;
    return change->message_to(owner, 1, player, "kind") == SV_INVALID &&
        change->message_to(owner, SV_MESSAGE_SERVER, human, "target") == SV_NOT_FOUND &&
        change->message_to(owner, SV_MESSAGE_SERVER, player, "") == SV_INVALID &&
        change->message_to(owner, SV_MESSAGE_SERVER, player, "private") == SV_OK;
}

/* Reads one item, or returns 0. */
static int read_item(SvOwner owner, SvEntity entity, SvItemState *state)
{
    state->size = sizeof *state;
    return game->item(owner, entity, state) == SV_OK;
}

/* Make, equip, attach, detach and remove items. Returns 1 when all checks pass. */
static int change_items(SvOwner owner)
{
    const SvVector at = { 12.0f, 20.0f, 30.0f };
    SvVector bad = at;
    SvItemState state;
    SvEntity gun = 0, gun2 = 0, mag = 0, bandage = 0, none = 0;
    uint32_t nan_bits = 0x7fc00000u;
    memcpy(&bad.x, &nan_bits, sizeof bad.x);
    if (change->item_create(owner, SV_ITEM_TYPE_COUNT, at, &none) != SV_INVALID ||
        change->item_create(owner, 26, at, &none) != SV_INVALID || change->item_create(owner, 0, at, NULL) != SV_INVALID ||
        change->item_create(owner, 0, bad, &none) != SV_INVALID || none != 0)
        return 0;
    if (change->item_create(owner, 0, at, &gun) != SV_OK || change->item_create(owner, 0, at, &gun2) != SV_OK ||
        change->item_create(owner, 1, at, &mag) != SV_OK || change->item_create(owner, 12, at, &bandage) != SV_OK ||
        !gun || !gun2 || !mag || !bandage)
        return 0;
    if (!read_item(owner, bandage, &state) || state.type != 12 || state.position.x != 12.0f || state.parent_human != 0)
        return 0;
    if (change->item_equip(owner, bandage, human, SV_ITEM_SLOT_COUNT) != SV_INVALID ||
        change->item_equip(owner, bandage, player, 3) != SV_NOT_FOUND ||
        change->item_equip(owner, player, human, 3) != SV_NOT_FOUND || change->item_equip(owner, bandage, human, 3) != SV_OK)
        return 0;
    if (!read_item(owner, bandage, &state) || state.parent_human != human || state.parent_slot != 3)
        return 0;
    /* Slot 2 takes only guns, so the bandage stays in slot 3. */
    if (change->item_equip(owner, bandage, human, 2) != SV_CONFLICT || !read_item(owner, bandage, &state) ||
        state.parent_slot != 3 || change->item_equip(owner, gun, human, 0) != SV_OK)
        return 0;
    if (change->item_attach(owner, gun, gun) != SV_INVALID || change->item_attach(owner, human, mag) != SV_NOT_FOUND ||
        change->item_attach(owner, gun, mag) != SV_OK)
        return 0;
    if (!read_item(owner, gun, &state) || state.child_count != 1 || state.children[0] != mag ||
        !read_item(owner, mag, &state) || state.parent_item != gun)
        return 0;
    /* The magazine already sits in a gun. A second gun must refuse it, or it would have two parents. */
    if (change->item_attach(owner, gun2, mag) != SV_CONFLICT || change->item_attach(owner, gun, mag) != SV_CONFLICT)
        return 0;
    if (!read_item(owner, gun2, &state) || state.child_count != 0)
        return 0;
    if (change->item_detach(owner, mag) != SV_OK || !read_item(owner, gun, &state) || state.child_count != 0 ||
        change->item_detach(owner, mag) != SV_STATE)
        return 0;
    return change->item_remove(owner, bandage) == SV_OK && change->item_remove(owner, player) == SV_NOT_FOUND;
}

/* Make and remove objects. The train piece (type 12) comes from the test program. Returns 1 when all checks pass. */
static int change_objects(SvOwner owner)
{
    const SvVector at = { 40.0f, 21.0f, 60.0f };
    SvVector bad = at;
    SvObjectState state = { sizeof state };
    SvEntity made = 0, none = 0, train = 0, page[8];
    uint32_t nan_bits = 0x7fc00000u, count = 0, next = 0, i;
    float yaw_nan;
    memcpy(&bad.x, &nan_bits, sizeof bad.x);
    memcpy(&yaw_nan, &nan_bits, sizeof yaw_nan);
    if (change->object_create(owner, 12, at, 0.0f, 0, &none) != SV_INVALID ||
        change->object_create(owner, 13, at, 0.0f, 0, &none) != SV_INVALID ||
        change->object_create(owner, SV_OBJECT_TYPE_COUNT + 100, at, 0.0f, 0, &none) != SV_INVALID ||
        change->object_create(owner, 0, at, 0.0f, SV_OBJECT_COLOR_MAX + 1, &none) != SV_INVALID ||
        change->object_create(owner, 0, at, 0.0f, -1, &none) != SV_INVALID ||
        change->object_create(owner, 0, at, 0.0f, 0, NULL) != SV_INVALID ||
        change->object_create(owner, 0, bad, 0.0f, 0, &none) != SV_INVALID ||
        change->object_create(owner, 0, at, yaw_nan, 0, &none) != SV_INVALID || none != 0)
        return 0;
    if (change->object_create(owner, 0, at, 1.5f, 3, &made) != SV_OK || !made || game->object(owner, made, &state) != SV_OK ||
        state.type != 0 || state.color != 3 || state.health != 100 || state.position.x != 40.0f ||
        state.position.y != 21.0f || state.position.z != 60.0f)
        return 0;
    if (game->entities(owner, SV_ENTITY_OBJECT, 0, page, 8, &count, &next) != SV_OK)
        return 0;
    for (i = 0; i < count; ++i)
        if (game->object(owner, page[i], &state) == SV_OK && state.type == 12)
            train = page[i];
    if (!train || change->object_remove(owner, train) != SV_DENIED || change->object_remove(owner, player) != SV_NOT_FOUND)
        return 0;
    return change->object_remove(owner, made) == SV_OK;
}

/* Make and remove a bot. Returns 0 when all checks pass, or the line of the check that failed. */
#define STEP(condition) do { if (!(condition)) return __LINE__; } while (0)
static int change_npc(SvOwner owner)
{
    const SvVector at = { 70.0f, 22.0f, 80.0f };
    static const char long_name[] = "0123456789012345678901234567890123456789";
    SvVector bad = at;
    SvPlayerState ps = { sizeof ps };
    SvHumanState hs = { sizeof hs };
    SvBoneState bs = { sizeof bs };
    SvEntity npc_player = 0, npc_human = 0, bob_player = 0, bob_human = 0, none = 0;
    uint32_t nan_bits = 0x7fc00000u;
    float yaw_nan;
    memcpy(&bad.x, &nan_bits, sizeof bad.x);
    memcpy(&yaw_nan, &nan_bits, sizeof yaw_nan);
    STEP(change->npc_create(owner, at, 0.0f, NULL, NULL, &none) == SV_INVALID);
    STEP(change->npc_create(owner, at, 0.0f, NULL, &none, NULL) == SV_INVALID);
    STEP(change->npc_create(owner, bad, 0.0f, NULL, &none, &none) == SV_INVALID);
    STEP(change->npc_create(owner, at, yaw_nan, NULL, &none, &none) == SV_INVALID && none == 0);
    STEP(change->npc_create(owner, at, 0.0f, long_name + 8, &none, &none) == SV_INVALID);
    STEP(change->npc_create(owner, at, 0.0f, "bad\nname", &none, &none) == SV_INVALID && none == 0);
    STEP(change->npc_create(owner, at, 1.0f, NULL, &npc_player, &npc_human) == SV_OK && npc_player && npc_human);
    STEP(game->player(owner, npc_player, &ps) == SV_OK && ps.is_bot == 1 && ps.team == 6 && ps.human == npc_human);
    STEP(strcmp(ps.name, "NPC") == 0);
    STEP(game->human(owner, npc_human, &hs) == SV_OK && hs.player == npc_player && hs.health == 100);
    STEP(game->bone(owner, npc_human, 0, &bs) == SV_OK && hs.position.x == bs.position.x && hs.position.y == bs.position.y &&
         hs.position.z == bs.position.z && hs.position.x != 0.0f);
    /* A bot with a name from the first update event, a longest name, a rename and a speech. */
    STEP(change->npc_create(owner, at, 2.0f, "Bob", &bob_player, &bob_human) == SV_OK);
    STEP(game->player(owner, bob_player, &ps) == SV_OK && strcmp(ps.name, "Bob") == 0);
    STEP(change->set_name(owner + 1, bob_player, "Zed") == SV_STATE);
    STEP(change->set_name(owner, bob_human, "Zed") == SV_NOT_FOUND && change->set_name(owner, 0, "Zed") == SV_NOT_FOUND);
    STEP(change->set_name(owner, bob_player, NULL) == SV_INVALID && change->set_name(owner, bob_player, long_name) == SV_INVALID);
    STEP(change->set_name(owner, bob_player, "a\tb") == SV_INVALID && change->set_name(owner, bob_player, "caf\xc3\xa9") == SV_INVALID);
    STEP(game->player(owner, bob_player, &ps) == SV_OK && strcmp(ps.name, "Bob") == 0);
    STEP(change->set_name(owner, bob_player, long_name + 9) == SV_OK);
    STEP(game->player(owner, bob_player, &ps) == SV_OK && strlen(ps.name) == 31);
    STEP(change->set_name(owner, bob_player, "") == SV_OK && game->player(owner, bob_player, &ps) == SV_OK && ps.name[0] == 0);
    STEP(change->set_name(owner, bob_player, "Alice") == SV_OK && game->player(owner, bob_player, &ps) == SV_OK && strcmp(ps.name, "Alice") == 0);
    STEP(change->speak(owner + 1, bob_human, "hello", 1) == SV_STATE);
    STEP(change->speak(owner, bob_player, "hello", 1) == SV_NOT_FOUND && change->speak(owner, 0, "hello", 1) == SV_NOT_FOUND);
    STEP(change->speak(owner, bob_human, "hello", -1) == SV_INVALID && change->speak(owner, bob_human, "hello", 3) == SV_INVALID);
    STEP(change->speak(owner, bob_human, NULL, 1) == SV_INVALID && change->speak(owner, bob_human, "", 1) == SV_INVALID);
    STEP(change->speak(owner, bob_human, "bad\ntext", 1) == SV_INVALID);
    STEP(change->speak(owner, bob_human, "0123456789012345678901234567890123456789012345678901234567890123", 1) == SV_INVALID);
    STEP(change->speak(owner, bob_human, "hello there", 2) == SV_OK);
    STEP(put(owner, pid_health, bob_human, -5) == SV_OK);
    STEP(change->speak(owner, bob_human, "I am dead", 1) == SV_STATE);
    /* human_remove ends the body of a real player. The body of a bot stays with npc_remove. */
    STEP(change->human_remove(owner + 1, npc_human) == SV_STATE);
    STEP(change->human_remove(owner, npc_player) == SV_NOT_FOUND && change->human_remove(owner, 0) == SV_NOT_FOUND);
    STEP(change->human_remove(owner, npc_human) == SV_DENIED && game->human(owner, npc_human, &hs) == SV_OK);
    STEP(change->npc_remove(owner, npc_human) == SV_NOT_FOUND);
    STEP(change->npc_remove(owner, player) == SV_DENIED);
    STEP(change->npc_remove(owner, npc_player) == SV_OK);
    STEP(change->npc_remove(owner, bob_player) == SV_OK);
    return 0;
}

/* The test program seats two humans in one car. The first rider leaves with stop 1 and the second with stop 0.
 * Returns 0 when all checks pass, or the line of the check that failed. */
static int vehicle_checks(SvOwner owner)
{
    SvEntity page[16], rider_a = 0, rider_b = 0, vehicle = 0, train = 0;
    SvHumanState hs = { sizeof hs };
    SvObjectState os = { sizeof os };
    uint32_t count = 0, next = 0, i;
    STEP(change->vehicle_exit(owner, human, 0) == SV_STATE);
    STEP(change->vehicle_exit(owner, human, 2) == SV_INVALID && change->vehicle_exit(owner, human, -1) == SV_INVALID);
    STEP(change->vehicle_exit(owner, player, 0) == SV_NOT_FOUND && change->vehicle_exit(owner, 0, 0) == SV_NOT_FOUND);
    STEP(change->vehicle_exit(owner + 1, human, 0) == SV_STATE);
    STEP(game->entities(owner, SV_ENTITY_HUMAN, 0, page, 16, &count, &next) == SV_OK);
    for (i = 0; i < count; ++i)
        if (game->human(owner, page[i], &hs) == SV_OK && hs.vehicle) {
            vehicle = hs.vehicle;
            if (hs.seat == 0)
                rider_a = page[i];
            else if (hs.seat == 1)
                rider_b = page[i];
        }
    STEP(rider_a && rider_b && vehicle);
    /* Each rider fills the seat that the human holds. An empty seat reads 0, and a rider that leaves empties its seat. */
    STEP(game->object(owner, vehicle, &os) == SV_OK && os.seat_count == 2 && os.occupants[0] == rider_a && os.occupants[1] == rider_b);
    STEP(!os.occupants[2] && !os.occupants[7]);
    STEP(change->vehicle_exit(owner, rider_a, 1) == SV_OK);
    STEP(game->human(owner, rider_a, &hs) == SV_OK && hs.vehicle == 0);
    STEP(game->object(owner, vehicle, &os) == SV_OK && !os.occupants[0] && os.occupants[1] == rider_b);
    STEP(change->vehicle_exit(owner, rider_a, 0) == SV_STATE);
    STEP(change->vehicle_exit(owner, rider_b, 0) == SV_OK);
    /* Seat both riders again, then take them out the same way, so the test program sees the same end state. */
    STEP(game->entities(owner, SV_ENTITY_OBJECT, 0, page, 16, &count, &next) == SV_OK);
    for (i = 0; i < count; ++i)
        if (game->object(owner, page[i], &os) == SV_OK && os.type == 12)
            train = page[i];
    STEP(train);
    STEP(change->vehicle_enter(owner + 1, rider_a, vehicle, 0) == SV_STATE);
    STEP(change->vehicle_enter(owner, player, vehicle, 0) == SV_NOT_FOUND && change->vehicle_enter(owner, rider_a, rider_b, 0) == SV_NOT_FOUND);
    STEP(change->vehicle_enter(owner, rider_a, train, 0) == SV_DENIED);
    STEP(change->vehicle_enter(owner, rider_a, vehicle, -1) == SV_INVALID && change->vehicle_enter(owner, rider_a, vehicle, 7) == SV_INVALID);
    STEP(game->human(owner, rider_a, &hs) == SV_OK && hs.vehicle == 0);
    STEP(change->vehicle_enter(owner, rider_a, vehicle, 0) == SV_OK);
    STEP(game->human(owner, rider_a, &hs) == SV_OK && hs.vehicle == vehicle && hs.seat == 0);
    STEP(change->vehicle_enter(owner, rider_a, vehicle, 1) == SV_STATE);
    STEP(change->vehicle_enter(owner, rider_b, vehicle, 0) == SV_CONFLICT);
    STEP(change->vehicle_enter(owner, rider_b, vehicle, 1) == SV_OK);
    STEP(game->human(owner, rider_b, &hs) == SV_OK && hs.vehicle == vehicle && hs.seat == 1);
    STEP(change->vehicle_exit(owner, rider_a, 1) == SV_OK);
    STEP(change->vehicle_exit(owner, rider_b, 0) == SV_OK);
    return 0;
}

/* The within query and the two visual events. The car stands at (720, 6, 740), the item at (20, 6, 30) and the human at
 * (100, 50, 200). Returns 0 when all checks pass, or the line of the check that failed. */
static int within_checks(SvOwner owner, SvEntity car, SvEntity thing)
{
    SvEntity found[4];
    float distance[4];
    uint32_t count = 99, nan_bits = 0x7fc00000u, i, hit = 0;
    SvVector bad = { 0.0f, 0.0f, 0.0f };
    float nan_value;
    memcpy(&nan_value, &nan_bits, sizeof nan_value);
    bad.x = nan_value;
    STEP(game->within(owner + 1, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, 5.0f, found, distance, 4, &count) == SV_STATE);
    STEP(game->within(owner, SV_ENTITY_PLAYER, (SvVector){ 100.0f, 50.0f, 200.0f }, 5.0f, found, distance, 4, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, bad, 5.0f, found, distance, 4, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, 0.0f, found, distance, 4, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, -1.0f, found, distance, 4, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, nan_value, found, distance, 4, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, SV_WITHIN_RADIUS_MAX + 1.0f, found, distance, 4, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, 5.0f, NULL, distance, 4, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, 5.0f, found, distance, 4, NULL) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, 5.0f, found, distance, 0, &count) == SV_INVALID);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, 5.0f, found, distance, SV_ENTITY_PAGE_MAX + 1, &count) == SV_INVALID);
    /* The human is at the center, and a far center finds nobody. */
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 100.0f, 50.0f, 200.0f }, 1.0f, found, distance, 4, &count) == SV_OK);
    for (i = 0; i < count; ++i)
        if (found[i] == human && distance[i] < 0.5f)
            hit = 1;
    STEP(hit);
    STEP(game->within(owner, SV_ENTITY_HUMAN, (SvVector){ 3000.0f, 50.0f, 3000.0f }, 1.0f, found, NULL, 4, &count) == SV_OK && count == 0);
    /* The car and the item. */
    STEP(game->within(owner, SV_ENTITY_OBJECT, (SvVector){ 720.0f, 6.0f, 741.0f }, 2.0f, found, distance, 4, &count) == SV_OK);
    for (hit = 0, i = 0; i < count; ++i)
        if (found[i] == car && distance[i] > 0.5f && distance[i] < 1.5f)
            hit = 1;
    STEP(hit);
    STEP(game->within(owner, SV_ENTITY_OBJECT, (SvVector){ 720.0f, 6.0f, 745.0f }, 2.0f, found, distance, 4, &count) == SV_OK && count == 0);
    STEP(game->within(owner, SV_ENTITY_ITEM, (SvVector){ 20.0f, 6.0f, 30.0f }, 1.0f, found, distance, 4, &count) == SV_OK);
    for (hit = 0, i = 0; i < count; ++i)
        if (found[i] == thing)
            hit = 1;
    STEP(hit);
    /* More matches than room: the first one is given and the answer is SV_LIMIT. */
    STEP(game->within(owner, SV_ENTITY_ITEM, (SvVector){ 0.0f, 0.0f, 0.0f }, SV_WITHIN_RADIUS_MAX, found, NULL, 1, &count) == SV_LIMIT && count == 1);
    /* The visual events. */
    STEP(change->bullet(owner + 1, 3, (SvVector){ 1.0f, 2.0f, 3.0f }, (SvVector){ 0.0f, 0.0f, 10.0f }, thing) == SV_STATE);
    STEP(change->bullet(owner, 3, (SvVector){ 1.0f, 2.0f, 3.0f }, (SvVector){ 0.0f, 0.0f, 10.0f }, player) == SV_NOT_FOUND);
    STEP(change->bullet(owner, 4, (SvVector){ 1.0f, 2.0f, 3.0f }, (SvVector){ 0.0f, 0.0f, 10.0f }, thing) == SV_INVALID);
    STEP(change->bullet(owner, 3, bad, (SvVector){ 0.0f, 0.0f, 10.0f }, thing) == SV_INVALID);
    STEP(change->bullet(owner, 3, (SvVector){ 1.0f, 2.0f, 3.0f }, bad, thing) == SV_INVALID);
    STEP(change->bullet(owner, 3, (SvVector){ 1.0f, 2.0f, 3.0f }, (SvVector){ 0.0f, 0.0f, 65.0f }, thing) == SV_INVALID);
    STEP(change->bullet(owner, 3, (SvVector){ 1.0f, 2.0f, 3.0f }, (SvVector){ 0.0f, 0.0f, 10.0f }, thing) == SV_OK);
    STEP(change->bullet_hit(owner + 1, 2, (SvVector){ 4.0f, 5.0f, 6.0f }, (SvVector){ 0.0f, 1.0f, 0.0f }) == SV_STATE);
    STEP(change->bullet_hit(owner, 4, (SvVector){ 4.0f, 5.0f, 6.0f }, (SvVector){ 0.0f, 1.0f, 0.0f }) == SV_INVALID);
    STEP(change->bullet_hit(owner, 2, bad, (SvVector){ 0.0f, 1.0f, 0.0f }) == SV_INVALID);
    STEP(change->bullet_hit(owner, 2, (SvVector){ 4.0f, 5.0f, 6.0f }, bad) == SV_INVALID);
    STEP(change->bullet_hit(owner, 2, (SvVector){ 4.0f, 5.0f, 6.0f }, (SvVector){ 0.0f, 9.0f, 0.0f }) == SV_INVALID);
    STEP(change->bullet_hit(owner, 2, (SvVector){ 4.0f, 5.0f, 6.0f }, (SvVector){ 0.0f, 1.0f, 0.0f }) == SV_OK);
    return 0;
}

static int world_checks(SvOwner owner);

/* The rows for the item types and the bullet types. The test program reads the tables after the tick, and again after the
 * plugin stops, when the host puts the first values back. Returns 0 when all checks pass, or the line of the check that failed. */
static int type_checks(SvOwner owner)
{
    uint32_t delay = 0, speed = 0, bmass = 0, bullet = 0, price = 0;
    SvPropInfo info = { sizeof info };
    SvValue v;
    STEP(props->find(owner, "item_type.fire_delay", &delay) == SV_OK && props->find(owner, "item_type.bullet_speed", &speed) == SV_OK);
    STEP(props->find(owner, "bullet_type.mass", &bmass) == SV_OK && props->find(owner, "item_type.bullet_type", &bullet) == SV_OK);
    STEP(props->find(owner, "item_type.price", &price) == SV_OK);
    STEP(props->info(owner, delay, &info) == SV_OK && info.entity_kind == 0 && info.count == 27 && info.type == SV_PROP_INT &&
         info.min == 1.0 && info.max == 3600.0);
    STEP(props->info(owner, bmass, &info) == SV_OK && info.count == 4 && info.type == SV_PROP_FLOAT);
    /* A world row takes entity 0 and a slot below the count. */
    v.i = 99;
    STEP(props->set(owner, delay, 0, 4, v) == SV_OK && props->get(owner, delay, 0, 4, &v) == SV_OK && v.i == 99);
    STEP(props->set(owner, delay, human, 4, v) == SV_INVALID);
    STEP(props->set(owner, delay, 0, 27, v) == SV_INVALID && props->get(owner, delay, 0, 27, &v) == SV_INVALID);
    v.i = 0;
    STEP(props->set(owner, delay, 0, 4, v) == SV_INVALID);
    v.i = 3601;
    STEP(props->set(owner, delay, 0, 4, v) == SV_INVALID);
    v.i = -100;
    STEP(props->add(owner, delay, 0, 4, v) == SV_INVALID);
    v.i = 4;
    STEP(props->set(owner, bullet, 0, 4, v) == SV_INVALID);
    v.i = 2;
    STEP(props->set(owner, bullet, 0, 4, v) == SV_OK);
    STEP(props->add(owner, bullet, 0, 4, v) == SV_DENIED);
    v.f = 21.5f;
    STEP(props->set(owner, speed, 0, 4, v) == SV_OK);
    v.f = 65.0f;
    STEP(props->set(owner, speed, 0, 4, v) == SV_INVALID);
    v.f = 0.02f;
    STEP(props->set(owner, bmass, 0, 3, v) == SV_OK && props->get(owner, bmass, 0, 3, &v) == SV_OK && v.f == 0.02f);
    v.f = 0.03f;
    STEP(props->set(owner, bmass, 0, 4, v) == SV_INVALID);
    /* A second change of the same slot keeps the first value for the restore. */
    v.i = 150;
    STEP(props->set(owner, delay, 0, 4, v) == SV_OK);
    v.i = 7;
    STEP(props->set(owner, price, 0, 12, v) == SV_OK);
    return world_checks(owner);
}

/* The rows of the round: the state, the timer and the three durations. The test program reads the game after the tick. */
static int world_checks(SvOwner owner)
{
    uint32_t state = 0, timer = 0, round_time = 0, wait_time = 0, end_time = 0;
    SvWorldState world = { sizeof world };
    SvValue v;
    STEP(props->find(owner, "world.state", &state) == SV_OK && props->find(owner, "world.timer", &timer) == SV_OK);
    STEP(props->find(owner, "world.round_time", &round_time) == SV_OK && props->find(owner, "world.wait_time", &wait_time) == SV_OK);
    STEP(props->find(owner, "world.end_time", &end_time) == SV_OK);
    v.i = 4;
    STEP(props->set(owner, state, 0, 0, v) == SV_INVALID);
    v.i = 0;
    STEP(props->set(owner, state, 0, 0, v) == SV_INVALID);
    v.i = 2;
    STEP(props->set(owner, state, 0, 0, v) == SV_OK && props->get(owner, state, 0, 0, &v) == SV_OK && v.i == 2);
    STEP(props->add(owner, state, 0, 0, v) == SV_DENIED);
    STEP(props->set(owner, state, human, 0, v) == SV_INVALID);
    v.i = 1234;
    STEP(props->set(owner, timer, 0, 0, v) == SV_OK && game->world(owner, &world) == SV_OK && world.timer_ticks == 1234);
    v.i = -1;
    STEP(props->set(owner, timer, 0, 0, v) == SV_INVALID);
    v.i = 100;
    STEP(props->add(owner, timer, 0, 0, v) == SV_OK && props->get(owner, timer, 0, 0, &v) == SV_OK && v.i == 1334);
    v.i = 599;
    STEP(props->set(owner, round_time, 0, 0, v) == SV_INVALID);
    v.i = 7200;
    STEP(props->set(owner, round_time, 0, 0, v) == SV_OK && game->world(owner, &world) == SV_OK && world.round_ticks == 7200);
    v.i = 59;
    STEP(props->set(owner, wait_time, 0, 0, v) == SV_INVALID && props->set(owner, end_time, 0, 0, v) == SV_INVALID);
    v.i = 216001;
    STEP(props->set(owner, wait_time, 0, 0, v) == SV_INVALID);
    v.i = 120;
    STEP(props->set(owner, wait_time, 0, 0, v) == SV_OK && props->set(owner, end_time, 0, 0, v) == SV_OK);
    STEP(game->world(owner, &world) == SV_OK && world.wait_ticks == 120 && world.end_ticks == 120);
    /* The clock: a multiple of 10 inside the range. Other values change nothing. */
    {
        uint32_t clock_id = 0;
        STEP(props->find(owner, "world.clock", &clock_id) == SV_OK);
        v.i = 1728005;
        STEP(props->set(owner, clock_id, 0, 0, v) == SV_INVALID);
        v.i = -10;
        STEP(props->set(owner, clock_id, 0, 0, v) == SV_INVALID);
        v.i = 0x3b5380;
        STEP(props->set(owner, clock_id, 0, 0, v) == SV_INVALID);
        v.i = 1728000;
        STEP(props->set(owner, clock_id, 0, 0, v) == SV_OK);
        STEP(game->world(owner, &world) == SV_OK && world.world_clock_raw == 1728000);
        STEP(props->get(owner, clock_id, 0, 0, &v) == SV_OK && v.i == 1728000);
        STEP(props->add(owner, clock_id, 0, 0, v) == SV_DENIED);
        STEP(props->set(owner, clock_id, human, 0, v) == SV_INVALID);
    }
    return 0;
}

static int same_vector(SvVector a, float x, float y, float z)
{
    return fabsf(a.x - x) < 0.0001f && fabsf(a.y - y) < 0.0001f && fabsf(a.z - z) < 0.0001f;
}

/* The speed and the spin of an item: set, add and read back. A held item and a bad value change nothing. The item thing
 * ends with the speed 2, 3, 4 and the spin 1, -0.5, 2.5, and the test program reads them from the game record. */
static int item_speed_checks(SvOwner owner, SvEntity thing, SvEntity rider)
{
    const SvVector bad_at = { 1.0f, 1.0f, 1.0f }, strong = { 60.0f, 30.0f, 0.0f };
    uint32_t speed = 0, spin = 0, frozen = 0, nan_bits = 0x7fc00000u;
    SvEntity held = 0;
    SvValue w, out;
    SvVector bad = bad_at;
    float nan_value;
    memcpy(&nan_value, &nan_bits, sizeof nan_value);
    bad.z = nan_value;
    STEP(props->find(owner, "item.velocity", &speed) == SV_OK && props->find(owner, "item.angular_velocity", &spin) == SV_OK);
    w.v = (SvVector){ 1.0f, 2.0f, 3.0f };
    STEP(props->set(owner + 1, speed, thing, 0, w) == SV_STATE && props->set(owner, speed, rider, 0, w) == SV_NOT_FOUND);
    STEP(props->set(owner, speed, thing, 1, w) == SV_INVALID);
    STEP(props->set(owner, speed, thing, 0, w) == SV_OK && props->get(owner, speed, thing, 0, &out) == SV_OK &&
         same_vector(out.v, 1.0f, 2.0f, 3.0f));
    STEP(push_to(owner, speed, thing, 0, bad_at) == SV_OK && props->get(owner, speed, thing, 0, &out) == SV_OK &&
         same_vector(out.v, 2.0f, 3.0f, 4.0f));
    w.v = strong;
    STEP(props->set(owner, speed, thing, 0, w) == SV_INVALID && push_to(owner, speed, thing, 0, strong) == SV_INVALID);
    w.v = bad;
    STEP(props->set(owner, speed, thing, 0, w) == SV_INVALID && push_to(owner, speed, thing, 0, bad) == SV_INVALID);
    STEP(props->get(owner, speed, thing, 0, &out) == SV_OK && same_vector(out.v, 2.0f, 3.0f, 4.0f));
    w.v = (SvVector){ 0.5f, -1.0f, 2.0f };
    STEP(props->set(owner, spin, thing, 0, w) == SV_OK && props->get(owner, spin, thing, 0, &out) == SV_OK &&
         same_vector(out.v, 0.5f, -1.0f, 2.0f));
    STEP(push_to(owner, spin, thing, 0, (SvVector){ 0.5f, 0.5f, 0.5f }) == SV_OK && props->get(owner, spin, thing, 0, &out) == SV_OK &&
         same_vector(out.v, 1.0f, -0.5f, 2.5f));
    w.v = strong;
    STEP(props->set(owner, spin, thing, 0, w) == SV_INVALID);
    STEP(change->item_create(owner, 12, (SvVector){ 10.0f, 5.0f, 10.0f }, &held) == SV_OK);
    STEP(change->item_equip(owner, held, rider, 3) == SV_OK);
    w.v = (SvVector){ 1.0f, 1.0f, 1.0f };
    STEP(props->set(owner, speed, held, 0, w) == SV_STATE && push_to(owner, speed, held, 0, bad_at) == SV_STATE);
    STEP(props->set(owner, spin, held, 0, w) == SV_STATE && push_to(owner, spin, held, 0, bad_at) == SV_STATE);
    STEP(props->get(owner, speed, held, 0, &out) == SV_OK && same_vector(out.v, 0.0f, 0.0f, 0.0f));
    STEP(props->find(owner, "item.frozen", &frozen) == SV_OK);
    w.i = 1;
    STEP(props->set(owner, frozen, held, 0, w) == SV_STATE);
    STEP(change->item_detach(owner, held) == SV_OK && change->item_remove(owner, held) == SV_OK);
    /* A frozen item loses its speed and stays at rest. A thawed item moves again, from rest. */
    STEP(change->item_create(owner, 12, (SvVector){ 12.0f, 5.0f, 12.0f }, &held) == SV_OK);
    w.v = (SvVector){ 1.0f, 1.0f, 1.0f };
    STEP(props->set(owner, speed, held, 0, w) == SV_OK);
    w.i = 2;
    STEP(props->set(owner, frozen, held, 0, w) == SV_INVALID);
    w.i = 1;
    STEP(props->set(owner + 1, frozen, held, 0, w) == SV_STATE);
    STEP(props->set(owner, frozen, held, 0, w) == SV_OK && props->get(owner, frozen, held, 0, &out) == SV_OK && out.i == 1);
    STEP(props->get(owner, speed, held, 0, &out) == SV_OK && same_vector(out.v, 0.0f, 0.0f, 0.0f));
    w.i = 0;
    STEP(props->set(owner, frozen, held, 0, w) == SV_OK && props->get(owner, frozen, held, 0, &out) == SV_OK && out.i == 0);
    /* A teleport wakes a frozen item, so a plugin freezes it again after each move. */
    w.i = 1;
    STEP(props->set(owner, frozen, held, 0, w) == SV_OK);
    STEP(change->teleport(owner, held, (SvVector){ 13.0f, 5.0f, 13.0f }) == SV_OK);
    STEP(props->get(owner, frozen, held, 0, &out) == SV_OK && out.i == 0);
    STEP(props->set(owner, frozen, held, 0, w) == SV_OK && props->get(owner, frozen, held, 0, &out) == SV_OK && out.i == 1);
    STEP(change->item_remove(owner, held) == SV_OK);
    return 0;
}

/* Teleport of a vehicle and of an item, and the rows for items, vehicles and accounts. The test program checks the
 * particles of the moved car afterwards. Returns 0 when all checks pass, or the line of the check that failed. */
static int move_checks(SvOwner owner)
{
    const SvVector target = { 720.0f, 6.0f, 740.0f }, spot = { 20.0f, 6.0f, 30.0f };
    SvVector bad = target;
    SvEntity car = 0, thing = 0, held = 0, rider = 0, train = 0, page[16];
    SvObjectState os = { sizeof os };
    SvItemState is = { sizeof is };
    SvHumanState hs = { sizeof hs };
    SvAccountState as = { sizeof as };
    uint32_t nan_bits = 0x7fc00000u, count = 0, next = 0, i, ammo = 0, item_life = 0, car_life = 0, car_health = 0, ban = 0;
    SvValue v;
    float nan_value;
    memcpy(&nan_value, &nan_bits, sizeof nan_value);
    bad.y = nan_value;
    STEP(change->object_create(owner, 0, (SvVector){ 700.0f, 5.0f, 700.0f }, 0.0f, 5, &car) == SV_OK);
    STEP(game->entities(owner, SV_ENTITY_OBJECT, 0, page, 16, &count, &next) == SV_OK);
    for (i = 0; i < count; ++i)
        if (game->object(owner, page[i], &os) == SV_OK && os.type == 12)
            train = page[i];
    STEP(train);
    STEP(change->teleport(owner + 1, car, target) == SV_STATE);
    STEP(change->teleport(owner, car, bad) == SV_INVALID);
    bad = target;
    bad.x = SV_POSITION_LIMIT + 1.0f;
    STEP(change->teleport(owner, car, bad) == SV_INVALID);
    STEP(change->teleport(owner, player, target) == SV_NOT_FOUND && change->teleport(owner, 0, target) == SV_NOT_FOUND);
    STEP(change->teleport(owner, account, target) == SV_NOT_FOUND);
    STEP(change->teleport(owner, train, target) == SV_DENIED);
    STEP(change->teleport(owner, car, target) == SV_OK);
    STEP(game->object(owner, car, &os) == SV_OK && fabsf(os.position.x - 720.0f) < 0.05f && fabsf(os.position.y - 6.0f) < 0.05f &&
         fabsf(os.position.z - 740.0f) < 0.05f);
    /* A free item moves, and an item that a human holds does not. */
    STEP(change->item_create(owner, 12, (SvVector){ 10.0f, 5.0f, 10.0f }, &thing) == SV_OK);
    STEP(change->teleport(owner, thing, spot) == SV_OK);
    STEP(game->item(owner, thing, &is) == SV_OK && fabsf(is.position.x - 20.0f) < 0.001f && fabsf(is.position.z - 30.0f) < 0.001f);
    STEP(game->entities(owner, SV_ENTITY_HUMAN, 0, page, 16, &count, &next) == SV_OK);
    for (i = 0; i < count; ++i)
        if (game->human(owner, page[i], &hs) == SV_OK && !hs.vehicle && page[i] != human && !hs.player)
            rider = page[i];
    STEP(rider);
    STEP(change->item_create(owner, 12, (SvVector){ 10.0f, 5.0f, 10.0f }, &held) == SV_OK);
    STEP(change->item_equip(owner, held, rider, 3) == SV_OK);
    STEP(change->teleport(owner, held, spot) == SV_STATE);
    STEP(change->item_detach(owner, held) == SV_OK);
    STEP(change->teleport(owner, held, spot) == SV_OK);
    STEP(change->item_remove(owner, held) == SV_OK);
    /* The rows. */
    STEP(props->find(owner, "item.ammo", &ammo) == SV_OK && props->find(owner, "item.time_to_live", &item_life) == SV_OK);
    STEP(props->find(owner, "object.time_to_live", &car_life) == SV_OK && props->find(owner, "object.health", &car_health) == SV_OK);
    STEP(props->find(owner, "account.ban_time", &ban) == SV_OK);
    v.i = 5;
    STEP(props->set(owner, ammo, thing, 0, v) == SV_OK && props->get(owner, ammo, thing, 0, &v) == SV_OK && v.i == 5);
    v.i = 1001;
    STEP(props->set(owner, ammo, thing, 0, v) == SV_INVALID);
    v.i = -6;
    STEP(props->add(owner, ammo, thing, 0, v) == SV_INVALID);
    v.i = 2;
    STEP(props->add(owner, ammo, thing, 0, v) == SV_OK && props->get(owner, ammo, thing, 0, &v) == SV_OK && v.i == 7);
    STEP(props->set(owner, ammo, human, 0, v) == SV_NOT_FOUND);
    v.i = 600;
    STEP(props->set(owner, item_life, thing, 0, v) == SV_OK && props->get(owner, item_life, thing, 0, &v) == SV_OK && v.i == 600);
    v.i = 65536;
    STEP(props->set(owner, item_life, thing, 0, v) == SV_INVALID);
    STEP(props->add(owner, item_life, thing, 0, v) == SV_DENIED);
    v.i = 77;
    STEP(props->set(owner, car_health, car, 0, v) == SV_OK && game->object(owner, car, &os) == SV_OK && os.health == 77);
    v.i = -1;
    STEP(props->set(owner, car_health, car, 0, v) == SV_INVALID);
    v.i = 1000001;
    STEP(props->set(owner, car_health, car, 0, v) == SV_INVALID);
    v.i = 90;
    STEP(props->add(owner, car_health, car, 0, v) == SV_OK && props->get(owner, car_health, car, 0, &v) == SV_OK && v.i == 167);
    v.i = 65535;
    STEP(props->set(owner, car_life, car, 0, v) == SV_OK && game->object(owner, car, &os) == SV_OK && os.time_to_live == 65535);
    STEP(props->set(owner, car_life, train, 0, v) == SV_DENIED);
    /* The speed of a train: only a locomotive, from 0 up with no upper bound, and -1 gives it back. */
    STEP(change->train_speed(owner, train, 0.0f) == SV_OK);
    {
        uint32_t speed_bits = 0x7fc00000u;
        float nan_speed;
        memcpy(&nan_speed, &speed_bits, sizeof nan_speed);
        STEP(change->train_speed(owner, train, nan_speed) == SV_INVALID && change->train_speed(owner, train, -0.5f) == SV_INVALID);
    }
    STEP(change->train_speed(owner, train, 3.0f) == SV_OK);
    STEP(change->train_speed(owner, car, 0.5f) == SV_DENIED);
    STEP(change->train_speed(owner, train, 0.4f) == SV_OK && change->train_speed(owner, train, -1.0f) == SV_OK);
    /* The stop of a train at a station: only the locomotive takes it. */
    {
        uint32_t stop_id = 0, target_id = 0, last_id = 0;
        STEP(props->find(owner, "train.stop_ticks", &stop_id) == SV_OK);
        v.i = 100;
        STEP(props->set(owner, stop_id, train, 0, v) == SV_OK && props->get(owner, stop_id, train, 0, &v) == SV_OK && v.i == 100);
        v.i = 0x4b1;
        STEP(props->set(owner, stop_id, train, 0, v) == SV_INVALID);
        v.i = -1;
        STEP(props->set(owner, stop_id, train, 0, v) == SV_INVALID);
        v.i = 5;
        STEP(props->set(owner, stop_id, car, 0, v) == SV_DENIED && props->add(owner, stop_id, train, 0, v) == SV_DENIED);
        /* The track pieces of a locomotive are read only. */
        STEP(props->find(owner, "train.track_target", &target_id) == SV_OK && props->find(owner, "train.track_last", &last_id) == SV_OK);
        STEP(props->get(owner, target_id, train, 0, &v) == SV_OK && props->get(owner, last_id, train, 0, &v) == SV_OK);
        v.i = 1;
        STEP(props->set(owner, target_id, train, 0, v) == SV_DENIED && props->set(owner, last_id, train, 0, v) == SV_DENIED);
        /* The off-track reads: a locomotive gives a number, a car gives 0, and both are read only. */
        {
            uint32_t off_id = 0, derail_id = 0;
            STEP(props->find(owner, "train.off_track_ticks", &off_id) == SV_OK && props->find(owner, "train.derailed", &derail_id) == SV_OK);
            STEP(props->get(owner, off_id, train, 0, &v) == SV_OK && v.i >= 0);
            STEP(props->get(owner, derail_id, train, 0, &v) == SV_OK && (v.i == 0 || v.i == 1));
            STEP(props->get(owner, derail_id, car, 0, &v) == SV_OK && v.i == 0);
            v.i = 1;
            STEP(props->set(owner, off_id, train, 0, v) == SV_DENIED && props->set(owner, derail_id, train, 0, v) == SV_DENIED);
        }
    }
    /* The color and the key of a vehicle. A piece of the train is refused. */
    {
        uint32_t color_id = 0, key_id = 0;
        SvValue saved_color, saved_train_color;
        STEP(props->find(owner, "object.color", &color_id) == SV_OK && props->find(owner, "object.key_away", &key_id) == SV_OK);
        STEP(props->get(owner, color_id, car, 0, &saved_color) == SV_OK);
        v.i = 3;
        STEP(props->set(owner, color_id, car, 0, v) == SV_OK && props->get(owner, color_id, car, 0, &v) == SV_OK && v.i == 3);
        v.i = 6;
        STEP(props->set(owner, color_id, car, 0, v) == SV_INVALID);
        v.i = -1;
        STEP(props->set(owner, color_id, car, 0, v) == SV_INVALID);
        v.i = 1;
        STEP(props->add(owner, color_id, car, 0, v) == SV_DENIED);
        /* The color does not touch the life or the physics of a train piece, so a train takes it. */
        STEP(props->get(owner, color_id, train, 0, &saved_train_color) == SV_OK);
        STEP(props->set(owner, color_id, train, 0, v) == SV_OK && props->get(owner, color_id, train, 0, &v) == SV_OK && v.i == 1);
        STEP(props->set(owner, color_id, train, 0, saved_train_color) == SV_OK);
        STEP(props->set(owner, key_id, car, 0, v) == SV_OK && props->get(owner, key_id, car, 0, &v) == SV_OK && v.i == 1);
        v.i = 2;
        STEP(props->set(owner, key_id, car, 0, v) == SV_INVALID);
        v.i = 0;
        STEP(props->set(owner, key_id, car, 0, v) == SV_OK && props->set(owner, key_id, train, 0, v) == SV_DENIED);
        /* The host test finds this car by its color, so the color goes back. */
        STEP(props->set(owner, color_id, car, 0, saved_color) == SV_OK);
    }
    v.i = 3;
    STEP(props->set(owner, ban, account, 0, v) == SV_OK && props->get(owner, ban, account, 0, &v) == SV_OK && v.i == 3);
    v.i = -1;
    STEP(props->set(owner, ban, account, 0, v) == SV_INVALID && props->set(owner, ban, player, 0, v) == SV_NOT_FOUND);
    v.i = 0;
    STEP(props->set(owner, ban, account, 0, v) == SV_OK);
    STEP(game->account(owner, account, &as) == SV_OK);
    {
        int within_line = item_speed_checks(owner, thing, rider);
        if (!within_line)
            within_line = within_checks(owner, car, thing);
        if (within_line)
            return within_line;
    }
    return type_checks(owner);
}

/* Sound, pushes and spawn protection. The test program reads the events and the records after the tick.
 * Returns 0 when all checks pass, or the line of the check that failed. */
static int effect_checks(SvOwner owner)
{
    const SvVector at = { 100.0f, 50.0f, 200.0f }, push = { 1.0f, 2.0f, 3.0f }, strong = { 60.0f, 30.0f, 0.0f };
    SvVector bad = at;
    SvEntity page[16], car = 0, train = 0;
    SvObjectState os = { sizeof os };
    uint32_t nan_bits = 0x7fc00000u, count = 0, next = 0, i;
    float nan_value;
    memcpy(&nan_value, &nan_bits, sizeof nan_value);
    bad.x = nan_value;
    STEP(change->sound(owner + 1, 21, at, 1.0f, 0.15f) == SV_STATE);
    STEP(change->sound(owner, 47, at, 1.0f, 0.15f) == SV_INVALID && change->sound(owner, UINT32_MAX, at, 1.0f, 0.15f) == SV_INVALID);
    STEP(change->sound(owner, 21, bad, 1.0f, 0.15f) == SV_INVALID);
    STEP(change->sound(owner, 21, at, nan_value, 0.15f) == SV_INVALID && change->sound(owner, 21, at, 1.0f, nan_value) == SV_INVALID);
    STEP(change->sound(owner, 21, at, -0.5f, 0.15f) == SV_INVALID && change->sound(owner, 21, at, SV_SOUND_VOLUME_MAX + 0.5f, 0.15f) == SV_INVALID);
    STEP(change->sound(owner, 21, at, 1.0f, 0.05f) == SV_INVALID && change->sound(owner, 21, at, 1.0f, SV_SOUND_PITCH_MAX + 1.0f) == SV_INVALID);
    STEP(change->sound(owner, 21, at, 1.0f, 0.15f) == SV_OK);
    STEP(push_to(owner + 1, pid_bone_velocity, human, 3, push) == SV_STATE && push_to(owner, pid_bone_velocity, player, 3, push) == SV_NOT_FOUND);
    STEP(push_to(owner, pid_bone_velocity, human, 15, push) == SV_INVALID && push_to(owner, pid_bone_velocity, human, 3, strong) == SV_INVALID);
    STEP(push_to(owner, pid_bone_velocity, human, 3, bad) == SV_INVALID);
    STEP(push_to(owner, pid_bone_velocity, human, 3, push) == SV_OK);
    STEP(game->entities(owner, SV_ENTITY_OBJECT, 0, page, 16, &count, &next) == SV_OK);
    for (i = 0; i < count; ++i)
        if (game->object(owner, page[i], &os) == SV_OK) {
            if (os.type == 12)
                train = page[i];
            else if (os.color == 4)
                car = page[i];
        }
    STEP(car && train);
    STEP(push_to(owner, pid_object_velocity, train, 0, push) == SV_DENIED && push_to(owner, pid_object_velocity, human, 0, push) == SV_NOT_FOUND);
    STEP(push_to(owner, pid_object_velocity, car, 0, strong) == SV_INVALID && push_to(owner, pid_object_velocity, car, 0, bad) == SV_INVALID);
    STEP(push_to(owner, pid_object_velocity, car, 0, push) == SV_OK);
    STEP(put(owner, pid_protect, human, -1) == SV_INVALID && put(owner, pid_protect, human, 21601) == SV_INVALID);
    STEP(put(owner, pid_protect, player, 5) == SV_NOT_FOUND);
    STEP(put(owner, pid_protect, human, 500) == SV_OK);
    return 0;
}

/* News lines. The test program starts with three lines and reads the events and the storage after the tick.
 * Returns 0 when all checks pass, or the line of the check that failed. */
static int headline_checks(SvOwner owner)
{
    char news[SV_HEADLINE_BUFFER], long_text[SV_HEADLINE_BUFFER + 1], text[SV_HEADLINE_BUFFER];
    SvWorldState world = { sizeof world };
    uint32_t n;
    memset(long_text, 'x', SV_HEADLINE_TEXT_MAX + 1);
    long_text[SV_HEADLINE_TEXT_MAX + 1] = 0;
    STEP(change->headline(owner + 1, 0, "late") == SV_STATE);
    STEP(change->headline(owner, 0, NULL) == SV_INVALID);
    STEP(change->headline(owner, 0, "bad\ttext") == SV_INVALID && change->headline(owner, 0, "caf\xc3\xa9") == SV_INVALID);
    STEP(change->headline(owner, 0, long_text) == SV_INVALID);
    /* A gap is refused, and so is an index beyond the limit. */
    STEP(change->headline(owner, 4, "gap") == SV_INVALID && change->headline(owner, 1025, "far") == SV_INVALID);
    STEP(change->headline(owner, UINT32_MAX, "far") == SV_INVALID);
    /* A refusal changes nothing. */
    STEP(game->world(owner, &world) == SV_OK && world.headline_count == 3);
    STEP(game->headline(owner, 0, news, sizeof news) == SV_OK && !strcmp(news, "first"));
    /* Replace a line, add one with 100 characters, and add an empty one. */
    STEP(change->headline(owner, 1, "second replaced") == SV_OK);
    memset(text, 'a', 100);
    memset(text + 63, 'b', 37);
    text[100] = 0;
    STEP(change->headline(owner, 3, text) == SV_OK);
    STEP(change->headline(owner, 4, "") == SV_OK);
    STEP(game->world(owner, &world) == SV_OK && world.headline_count == 5);
    STEP(game->headline(owner, 1, news, sizeof news) == SV_OK && !strcmp(news, "second replaced"));
    STEP(game->headline(owner, 3, news, sizeof news) == SV_OK && !strcmp(news, text));
    STEP(game->headline(owner, 4, news, sizeof news) == SV_OK && !news[0]);
    /* Fill the list. The game keeps 1,024 lines. */
    for (n = 5; n < SV_HEADLINE_COUNT_MAX; ++n)
        STEP(change->headline(owner, n, "fill") == SV_OK);
    STEP(game->world(owner, &world) == SV_OK && world.headline_count == SV_HEADLINE_COUNT_MAX);
    STEP(change->headline(owner, SV_HEADLINE_COUNT_MAX, "full") == SV_LIMIT);
    STEP(change->headline(owner, SV_HEADLINE_COUNT_MAX - 1, "last") == SV_OK);
    STEP(game->headline(owner, SV_HEADLINE_COUNT_MAX - 1, news, sizeof news) == SV_OK && !strcmp(news, "last"));
    STEP(game->headline(owner, SV_HEADLINE_COUNT_MAX, news, sizeof news) == SV_NOT_FOUND);
    return 0;
}

static int connection_ip(const SvConnectionState *state, uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    const uint8_t real[4] = {a, b, c, d}, masked[4] = {0};
    return state->flags == (network_allowed ? 0u : SV_CONNECTION_MASKED) &&
        !memcmp(state->ip, network_allowed ? real : masked, 4);
}

static SvResult SV_CALL connection_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    struct { SvConnectionState state; uint32_t guard; } out = { { sizeof(SvConnectionState) }, 0x12345678u };
    SvConnectionState before;
    (void)actor;
    if (!strncmp(arguments, "stale ", 6)) {
        SvEntity stale;
        CHECK(sscanf(arguments + 6, "%llu", &stale) == 1);
        CHECK(game->connection(owner, stale, &out.state) == SV_NOT_FOUND);
        CHECK(out.guard == 0x12345678u);
        return SV_OK;
    }
    if (!strncmp(arguments, "ids_", 4)) {
        SvConnectionState again = { sizeof again };
        CHECK(game->connection(owner, player, &out.state) == SV_OK);
        CHECK(game->connection(owner, player, &again) == SV_OK && again.address_id == out.state.address_id &&
            again.network_id == out.state.network_id);
        if (!strcmp(arguments, "ids_first")) {
            char id_line[96];
            network_address_id = out.state.address_id;
            network_prefix_id = out.state.network_id;
            snprintf(id_line, sizeof id_line, "NETWORK_IDS %u %u", network_address_id, network_prefix_id);
            CHECK(host->log(owner, id_line) == SV_OK);
        } else if (!strcmp(arguments, "ids_same")) {
            CHECK(out.state.address_id != network_address_id && out.state.network_id == network_prefix_id);
        } else {
            CHECK(out.state.address_id != network_address_id && out.state.network_id != network_prefix_id);
        }
        return SV_OK;
    }
    if (!strncmp(arguments, "joined ", 7)) {
        SvEntity joined;
        unsigned port;
        CHECK(sscanf(arguments + 7, "%llu %u", &joined, &port) == 2);
        CHECK(game->connection(owner, joined, &out.state) == SV_OK);
        CHECK(connection_ip(&out.state, 127, 0, 0, 1));
        CHECK(out.state.port == port && out.state.idle_ticks == 0 && out.state.spectate == 0);
        CHECK(out.guard == 0x12345678u);
        return SV_OK;
    }
    CHECK(game->connection(owner + 1, player, NULL) == SV_STATE);
    CHECK(game->connection(owner, human, &out.state) == SV_NOT_FOUND);
    CHECK(game->connection(owner, player, NULL) == SV_INVALID);
    out.state.size--;
    before = out.state;
    CHECK(game->connection(owner, player, &out.state) == SV_INVALID && !memcmp(&before, &out.state, sizeof before));
    out.state.size = sizeof out.state;
    before = out.state;
    if (!strcmp(arguments, "missing")) {
        CHECK(game->connection(owner, player, &out.state) == SV_NOT_FOUND);
        CHECK(!memcmp(&before, &out.state, sizeof before));
    } else if (!strcmp(arguments, "badcount")) {
        CHECK(game->connection(owner, player, &out.state) == SV_STATE);
        CHECK(!memcmp(&before, &out.state, sizeof before));
    } else {
        CHECK(game->connection(owner, player, &out.state) == SV_OK);
        CHECK(connection_ip(&out.state, 203, 0, 113, 9));
        CHECK(out.state.port == 12345 && out.state.idle_ticks == 77 && out.state.spectate == -1);
    }
    CHECK(out.guard == 0x12345678u);
    return SV_OK;
}

static SvResult SV_CALL account_save_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    SvAccountState state = { sizeof state };
    (void)owner;
    (void)actor;
    if (!strcmp(arguments, "clear")) {
        account_saves = 0;
        saved_account = 0;
        saved_reason = UINT32_MAX;
    } else if (!strcmp(arguments, "bulk")) {
        CHECK(account_saves == 1 && saved_account == 0 && saved_reason == SV_ACCOUNT_SAVE_DISK);
    } else if (!strcmp(arguments, "leave")) {
        CHECK(account_saves == 1 && game->account(owner, saved_account, &state) == SV_OK && state.money == 321 && saved_reason == SV_ACCOUNT_SAVE_DISCONNECT);
    } else if (!strcmp(arguments, "stale")) {
        CHECK(account_saves == 1 && saved_account && game->account(owner, saved_account, &state) == SV_NOT_FOUND);
    } else {
        CHECK(account_saves == 0);
    }
    return SV_OK;
}

static SvResult SV_CALL reset_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    SvWorldState before = { sizeof before }, after = { sizeof after };
    (void)actor;
    (void)arguments;
    CHECK(game->world(owner, &before) == SV_OK);
    CHECK(change->world_reset(owner + 1) == SV_STATE);
    CHECK(change->world_reset(owner) == SV_OK && change->world_reset(owner) == SV_STATE);
    CHECK(game->world(owner, &after) == SV_OK && after.reset_sequence == before.reset_sequence);
    return SV_OK;
}

static SvResult SV_CALL runtime_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    uint32_t value = 0xabcdef01u, i;
    static const uint32_t expected[] = {3068287380u, 1964144611u, 1062108134u, 3527336461u};
    (void)actor;
    if (!strcmp(arguments, "random")) {
        CHECK(host->random(owner + 1, &value) == SV_STATE && value == 0xabcdef01u);
        CHECK(host->random(owner, NULL) == SV_INVALID);
        CHECK(random_index < 4 && host->random(owner, &value) == SV_OK && value == expected[random_index]);
        ++random_index;
    } else if (!strcmp(arguments, "arm")) {
        CHECK(host->after(owner + 1, 1, 10) == SV_STATE && host->every(owner + 1, 1, 10) == SV_STATE);
        CHECK(host->after(owner, 0, 10) == SV_INVALID && host->every(owner, 0, 10) == SV_INVALID);
        CHECK(host->after(owner, 9, 10) == SV_OK && host->after(owner, 1, 10) == SV_OK);
        CHECK(host->every(owner, 2, 20) == SV_OK);
        for (i = 0; i < SV_TIMER_MAX - 2; ++i)
            CHECK(host->after(owner, UINT32_MAX, 100 + i) == SV_OK);
        CHECK(host->after(owner, 1, 500) == SV_LIMIT && host->every(owner, 1, 500) == SV_LIMIT);
        CHECK(host->every(owner, 2, 20) == SV_OK);
        timer_once = timer_repeat = timer_rearm = timer_ticks = 0;
        timers_armed = 1;
    } else if (!strcmp(arguments, "one")) {
        CHECK(timer_ticks == 1 && timer_once == 1 && timer_repeat == 0 && timer_rearm == 0);
    } else if (!strcmp(arguments, "two")) {
        CHECK(timer_ticks == 2 && timer_once == 1 && timer_repeat == 1 && timer_rearm == 0);
    } else if (!strcmp(arguments, "three")) {
        CHECK(timer_ticks == 3 && timer_once == 1 && timer_repeat == 1 && timer_rearm == 1);
    } else if (!strcmp(arguments, "four")) {
        CHECK(timer_ticks == 4 && timer_once == 1 && timer_repeat == 2 && timer_rearm == 1);
    } else if (!strcmp(arguments, "clear")) {
        CHECK(host->subscribe(owner, FIXTURE_EVENTS & ~SV_EVENT_EXT_BIT(1), tick) == SV_OK);
        CHECK(host->after(owner, 1, 1) == SV_STATE);
        CHECK(host->subscribe(owner, FIXTURE_EVENTS, tick) == SV_OK);
        timers_armed = 0;
    } else {
        return SV_INVALID;
    }
    return SV_OK;
}

static int bone_mass_checks(SvOwner owner)
{
    uint32_t id, slot;
    SvPropInfo info = { sizeof info };
    SvValue value = {0}, out;
    SvBoneState bone = { sizeof bone };
    STEP(props->find(owner, "human.bone_mass", &id) == SV_OK);
    STEP(props->info(owner, id, &info) == SV_OK && info.type == SV_PROP_FLOAT && info.count == 15 &&
        info.min == 0.5 && info.max == 50000000 && info.ops == (SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD));
    for (slot = 0; slot < 15; ++slot) {
        value.f = slot ? 500.0f : 0.5f;
        STEP(props->set(owner, id, human, slot, value) == SV_OK);
        STEP(props->get(owner, id, human, slot, &out) == SV_OK && out.f == value.f);
        STEP(game->bone(owner, human, slot, &bone) == SV_OK && bone.mass == value.f);
    }
    value.f = 0.25f;
    STEP(props->set(owner, id, human, 0, value) == SV_INVALID);
    value.f = 50000004.0f;
    STEP(props->set(owner, id, human, 0, value) == SV_INVALID);
    value.f = -0.25f;
    STEP(props->add(owner, id, human, 0, value) == SV_INVALID);
    value.f = 50000000.0f;
    STEP(props->set(owner, id, human, 14, value) == SV_OK);
    value.f = 4.0f;
    STEP(props->add(owner, id, human, 14, value) == SV_INVALID);
    value.f = 500.0f;
    STEP(props->set(owner, id, human, 14, value) == SV_OK);
    value.f = 1.0f;
    STEP(props->add(owner, id, human, 0, value) == SV_OK);
    STEP(props->get(owner, id, human, 0, &out) == SV_OK && out.f == 1.5f);
    value.f = NAN;
    STEP(props->set(owner, id, human, 0, value) == SV_INVALID && props->add(owner, id, human, 0, value) == SV_INVALID);
    value.f = INFINITY;
    STEP(props->set(owner, id, human, 0, value) == SV_INVALID && props->add(owner, id, human, 0, value) == SV_INVALID);
    value.f = 2.0f;
    STEP(props->set(owner, id, human, 15, value) == SV_INVALID && props->get(owner, id, human, 15, &out) == SV_INVALID);
    STEP(props->add(owner, id, human, 15, value) == SV_INVALID);
    STEP(props->set(owner + 1, id, human, 0, value) == SV_STATE);
    STEP(props->set(owner, id, player, 0, value) == SV_NOT_FOUND);
    STEP(props->get(owner, id, human, 0, &out) == SV_OK && out.f == 1.5f);
    return 0;
}

/* The property table itself: names, descriptions, operations and the checks that do not belong to one row.
 * Returns 0 when all checks pass, or the line of the check that failed. */
static int props_checks(SvOwner owner)
{
    SvPropInfo info = { sizeof info }, small = { 4 };
    SvValue v = { 0 }, vel;
    uint32_t id = 0, count = 0;
    STEP(props->find(owner + 1, "human.health", &id) == SV_STATE);
    STEP(props->find(owner, NULL, &id) == SV_INVALID && props->find(owner, "human.health", NULL) == SV_INVALID);
    STEP(props->find(owner, "", &id) == SV_INVALID && props->find(owner, "no.such", &id) == SV_NOT_FOUND);
    STEP(props->find(owner, "0123456789012345678901234567890123456789", &id) == SV_INVALID);
    STEP(props->find(owner, "human.health", &id) == SV_OK && id == pid_health);
    STEP(props->info(owner, 0, &info) == SV_NOT_FOUND && props->info(owner, 9999, &info) == SV_NOT_FOUND);
    STEP(props->info(owner, id, NULL) == SV_INVALID && props->info(owner, id, &small) == SV_INVALID);
    STEP(props->info(owner + 1, id, &info) == SV_STATE);
    STEP(props->info(owner, id, &info) == SV_OK && info.id == id && info.entity_kind == SV_ENTITY_HUMAN &&
         info.type == SV_PROP_INT && info.count == 1 && info.min == -100.0 && info.max == 1000.0 &&
         !strcmp(info.name, "human.health") && info.ops == (SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD));
    for (id = 1; props->info(owner, id, &info) == SV_OK; ++id) {
        STEP(info.id == id);
        ++count;
    }
    STEP(count == 48);
    /* Read. */
    STEP(props->get(owner, pid_health, human, 0, &v) == SV_OK && v.i == 80);
    STEP(props->get(owner, pid_health, player, 0, &v) == SV_NOT_FOUND && props->get(owner, pid_health, human, 1, &v) == SV_INVALID);
    STEP(props->get(owner, pid_health, human, 0, NULL) == SV_INVALID && props->get(owner, 0, human, 0, &v) == SV_NOT_FOUND);
    STEP(props->get(owner + 1, pid_health, human, 0, &v) == SV_STATE);
    STEP(props->get(owner, pid_bone_velocity, human, 14, &vel) == SV_OK && props->get(owner, pid_bone_velocity, human, 15, &vel) == SV_INVALID);
    STEP(props->get(owner, pid_object_velocity, object, 0, &vel) == SV_OK);
    /* A bone velocity accepts SET with the same slot and length bounds. */
    v.v = (SvVector){ 0, 0, 0 };
    STEP(props->set(owner, pid_bone_velocity, human, 0, v) == SV_OK);
    STEP(props->get(owner, pid_bone_velocity, human, 0, &vel) == SV_OK && vel.v.x == 0 && vel.v.y == 0 && vel.v.z == 0);
    v.v.x = 65;
    STEP(props->set(owner, pid_bone_velocity, human, 0, v) == SV_INVALID);
    STEP(props->set(owner, pid_bone_velocity, human, 15, v) == SV_INVALID);
    STEP(props->set(owner, pid_object_velocity, object, 0, v) == SV_DENIED);
    STEP(props->add(owner, pid_godmode, player, 0, v) == SV_DENIED && props->add(owner, pid_bleeding, human, 0, v) == SV_DENIED);
    /* Add to a number: the sum must stay in the range, and an error changes nothing. */
    v.i = 5;
    STEP(props->add(owner, pid_health, human, 0, v) == SV_OK && props->get(owner, pid_health, human, 0, &v) == SV_OK && v.i == 85);
    v.i = 1000;
    STEP(props->add(owner, pid_health, human, 0, v) == SV_INVALID && props->get(owner, pid_health, human, 0, &v) == SV_OK && v.i == 85);
    v.i = INT32_MAX;
    STEP(props->add(owner, pid_health, human, 0, v) == SV_INVALID);
    v.i = INT32_MIN;
    STEP(props->add(owner, pid_health, human, 0, v) == SV_INVALID);
    /* A health above 100 is allowed up to 1000 (N29). */
    v.i = 100;
    STEP(props->add(owner, pid_health, human, 0, v) == SV_OK && props->get(owner, pid_health, human, 0, &v) == SV_OK && v.i == 185);
    v.i = -105;
    STEP(props->add(owner, pid_health, human, 0, v) == SV_OK && props->get(owner, pid_health, human, 0, &v) == SV_OK && v.i == 80);
    /* A row that a plugin area added: a world property, with no entity. */
    STEP(props->find(owner, "test.world", &id) == SV_OK && props->info(owner, id, &info) == SV_OK && info.entity_kind == 0 &&
         info.max == 10.0);
    STEP(props->get(owner, id, 0, 0, &v) == SV_OK && v.i == 0 && props->get(owner, id, player, 0, &v) == SV_INVALID);
    v.i = 11;
    STEP(props->set(owner, id, 0, 0, v) == SV_INVALID);
    v.i = 3;
    STEP(props->add(owner, id, 0, 0, v) == SV_OK && props->add(owner, id, 0, 0, v) == SV_OK);
    STEP(props->get(owner, id, 0, 0, &v) == SV_OK && v.i == 6);
    v.i = 5;
    STEP(props->add(owner, id, 0, 0, v) == SV_INVALID && props->get(owner, id, 0, 0, &v) == SV_OK && v.i == 6);
    v.i = 5;
    STEP(props->set(owner, id, 0, 0, v) == SV_OK);
    return 0;
}

/* The damage scales: float rows with a range, an add, and the kind check. The test program sets the values that it
 * reads after the tick: taken 0.5 and dealt 2 for the human, taken 0.5 for the car. */
static int damage_checks(SvOwner owner)
{
    uint32_t taken = 0, dealt = 0, scale = 0, i, count = 0, next = 0;
    SvEntity page[16], car = 0;
    SvObjectState os = { sizeof os };
    SvPropInfo info = { sizeof info };
    SvValue v;
    uint32_t nan_bits = 0x7fc00000u;
    STEP(props->find(owner, "human.damage_taken_scale", &taken) == SV_OK && props->find(owner, "human.damage_dealt_scale", &dealt) == SV_OK);
    STEP(props->find(owner, "object.damage_taken_scale", &scale) == SV_OK);
    STEP(props->info(owner, taken, &info) == SV_OK && info.type == SV_PROP_FLOAT && info.entity_kind == SV_ENTITY_HUMAN &&
         info.min == 0.0 && info.max == 100.0 && info.ops == (SV_PROP_GET | SV_PROP_SET | SV_PROP_ADD));
    STEP(game->entities(owner, SV_ENTITY_OBJECT, 0, page, 16, &count, &next) == SV_OK);
    for (i = 0; i < count; ++i)
        if (game->object(owner, page[i], &os) == SV_OK && os.type != 12 && os.color == 4)
            car = page[i];
    STEP(car);
    STEP(props->get(owner, taken, human, 0, &v) == SV_OK && v.f == 1.0f && props->get(owner, scale, car, 0, &v) == SV_OK && v.f == 1.0f);
    v.f = -0.1f;
    STEP(props->set(owner, taken, human, 0, v) == SV_INVALID);
    v.f = 100.5f;
    STEP(props->set(owner, taken, human, 0, v) == SV_INVALID);
    memcpy(&v.f, &nan_bits, sizeof v.f);
    STEP(props->set(owner, taken, human, 0, v) == SV_INVALID && props->add(owner, taken, human, 0, v) == SV_INVALID);
    v.f = 0.25f;
    STEP(props->set(owner, taken, human, 0, v) == SV_OK && props->add(owner, taken, human, 0, v) == SV_OK);
    v.f = 99.9f;
    STEP(props->add(owner, taken, human, 0, v) == SV_INVALID);
    STEP(props->get(owner, taken, human, 0, &v) == SV_OK && v.f == 0.5f);
    v.f = 2.0f;
    STEP(props->set(owner, dealt, human, 0, v) == SV_OK);
    v.f = 0.5f;
    STEP(props->set(owner, scale, car, 0, v) == SV_OK);
    STEP(props->set(owner, taken, player, 0, v) == SV_NOT_FOUND && props->set(owner, scale, human, 0, v) == SV_NOT_FOUND);
    return 0;
}

/* The test program puts a car with two faces in the world. Face 0 is the plane x = 500 and face 1 is the plane z = 150.
 * The head of the human faces -z from (100, 51, 200). The level is the flat ground at height 0. */
static int line_checks(SvOwner owner)
{
    const SvVector across_a = { 490.0f, 2.0f, 2.0f }, across_b = { 510.0f, 2.0f, 2.0f };
    const SvVector level_a = { 600.0f, 10.0f, 600.0f }, level_b = { 600.0f, -10.0f, 600.0f };
    const SvVector body_a = { 100.0f, 50.0f, 190.0f }, body_b = { 100.0f, 50.0f, 210.0f };
    SvVector bad = across_a, far_end = { 490.0f, 2.0f, 5000.0f };
    SvLineHit hit = { sizeof hit }, small = { 4 };
    SvObjectState os = { sizeof os };
    uint32_t nan_bits = 0x7fc00000u;
    float nan_value;
    memcpy(&nan_value, &nan_bits, sizeof nan_value);
    /* Bad input. */
    STEP(game->line(owner + 1, across_a, across_b, SV_LINE_OBJECTS, 0, &hit) == SV_STATE);
    STEP(game->line(owner, across_a, across_b, SV_LINE_OBJECTS, 0, NULL) == SV_INVALID);
    STEP(game->line(owner, across_a, across_b, SV_LINE_OBJECTS, 0, &small) == SV_INVALID);
    STEP(game->line(owner, across_a, across_b, 0, 0, &hit) == SV_INVALID);
    STEP(game->line(owner, across_a, across_b, SV_LINE_ALL + 1, 0, &hit) == SV_INVALID);
    STEP(game->line(owner, across_a, across_a, SV_LINE_ALL, 0, &hit) == SV_INVALID);
    STEP(game->line(owner, across_a, far_end, SV_LINE_ALL, 0, &hit) == SV_INVALID);
    bad.y = nan_value;
    STEP(game->line(owner, bad, across_b, SV_LINE_ALL, 0, &hit) == SV_INVALID);
    bad = across_a;
    bad.x = SV_POSITION_LIMIT + 1.0f;
    STEP(game->line(owner, bad, across_b, SV_LINE_ALL, 0, &hit) == SV_INVALID);
    STEP(game->line(owner, across_a, across_b, SV_LINE_ALL, player, &hit) == SV_NOT_FOUND);
    /* The car. */
    hit.kind = 99;
    STEP(game->line(owner, across_a, across_b, SV_LINE_OBJECTS, 0, &hit) == SV_OK && hit.kind == SV_HIT_OBJECT);
    STEP(hit.entity && game->object(owner, hit.entity, &os) == SV_OK && os.color == 4 && hit.bone == -1);
    STEP(hit.position.x > 499.99f && hit.position.x < 500.01f && hit.fraction > 0.49f && hit.fraction < 0.51f);
    STEP(hit.distance > 9.9f && hit.distance < 10.1f);
    STEP(game->line(owner, across_a, across_b, SV_LINE_LEVEL | SV_LINE_HUMANS, 0, &hit) == SV_OK && hit.kind == SV_HIT_NONE &&
         hit.entity == 0 && hit.fraction == 1.0f && hit.position.x == 0.0f);
    /* The level. */
    STEP(game->line(owner, level_a, level_b, SV_LINE_LEVEL, 0, &hit) == SV_OK && hit.kind == SV_HIT_LEVEL && hit.entity == 0);
    STEP(hit.position.y > -0.01f && hit.position.y < 0.01f && hit.fraction > 0.49f && hit.fraction < 0.51f);
    STEP(game->line(owner, level_a, level_b, SV_LINE_OBJECTS | SV_LINE_HUMANS, 0, &hit) == SV_OK && hit.kind == SV_HIT_NONE);
    /* A human, and the ignore rule. */
    STEP(game->line(owner, body_a, body_b, SV_LINE_HUMANS, 0, &hit) == SV_OK && hit.kind == SV_HIT_HUMAN && hit.entity == human);
    STEP(hit.bone >= 0 && hit.bone < 15 && hit.fraction > 0.3f && hit.fraction < 0.7f);
    STEP(game->line(owner, body_a, body_b, SV_LINE_HUMANS, human, &hit) == SV_OK && hit.kind == SV_HIT_NONE);
    /* The nearest of all kinds: the car plane z = 150 stands before the human when the line starts at z = 100. */
    STEP(game->line(owner, (SvVector){ 100.0f, 51.0f, 100.0f }, body_b, SV_LINE_ALL, 0, &hit) == SV_OK &&
         hit.kind == SV_HIT_OBJECT && hit.position.z > 149.99f && hit.position.z < 150.01f);
    /* The aim of the human. */
    STEP(game->aim(owner, human, 100.0f, SV_LINE_OBJECTS, &hit) == SV_OK && hit.kind == SV_HIT_OBJECT);
    STEP(hit.distance > 49.0f && hit.distance < 51.0f && hit.position.z > 149.99f && hit.position.z < 150.01f);
    STEP(game->aim(owner, human, 40.0f, SV_LINE_ALL, &hit) == SV_OK && hit.kind == SV_HIT_NONE);
    STEP(game->aim(owner, human, 0.0f, SV_LINE_ALL, &hit) == SV_INVALID && game->aim(owner, human, nan_value, SV_LINE_ALL, &hit) == SV_INVALID);
    STEP(game->aim(owner, human, SV_LINE_LENGTH_MAX + 1.0f, SV_LINE_ALL, &hit) == SV_INVALID);
    STEP(game->aim(owner, player, 10.0f, SV_LINE_ALL, &hit) == SV_NOT_FOUND && game->aim(owner, human, 10.0f, 0, &hit) == SV_INVALID);
    STEP(game->aim(owner + 1, human, 10.0f, SV_LINE_ALL, &hit) == SV_STATE);
    return 0;
}

/* Bad input must change nothing. The test program checks the game state after the tick. */
static SvResult write_checks(SvOwner owner)
{
    static const char longest[] = "0123456789012345678901234567890123456789012345678901234567890123";
    SvHumanState h = { sizeof h };
    SvVector target = { 100.0f, 50.0f, 200.0f }, bad = target;
    uint32_t nan_bits = 0x7fc00000u, inf_bits = 0x7f800000u;
    HANDLE thread;
    DWORD code;
    CHECK(change->message(owner, SV_MESSAGE_SERVER, NULL) == SV_INVALID);
    CHECK(change->message(owner, 1, "kind") == SV_INVALID);
    CHECK(change->message(owner, SV_MESSAGE_SERVER, "") == SV_INVALID);
    CHECK(change->message(owner, SV_MESSAGE_SERVER, "bad\ntext") == SV_INVALID);
    CHECK(change->message(owner, SV_MESSAGE_SERVER, longest) == SV_INVALID);
    CHECK(change->message(owner + 1, SV_MESSAGE_SERVER, "owner") == SV_STATE);
    CHECK(change->message(owner, SV_MESSAGE_SERVER, longest + 1) == SV_OK);
    CHECK(change->message(owner, SV_MESSAGE_ADMIN, "admin line") == SV_OK);
    CHECK(change->add_money(owner, account, INT32_MAX) == SV_INVALID);
    CHECK(change->add_money(owner, human, 5) == SV_NOT_FOUND);
    CHECK(change->add_money(owner, account, 500) == SV_OK);
    CHECK(put(owner, pid_godmode, player, 2) == SV_INVALID);
    CHECK(put(owner, pid_godmode, human, 1) == SV_NOT_FOUND);
    CHECK(put(owner, pid_godmode, player, 1) == SV_OK);
    CHECK(put(owner, pid_health, human, 1001) == SV_INVALID);
    CHECK(put(owner, pid_health, human, -101) == SV_INVALID);
    CHECK(put(owner, pid_health, human, 1000) == SV_OK);
    CHECK(put(owner, pid_health, player, 5) == SV_NOT_FOUND);
    CHECK(put(owner, pid_health, human, 80) == SV_OK);
    memcpy(&bad.x, &nan_bits, sizeof bad.x);
    CHECK(change->teleport(owner, human, bad) == SV_INVALID);
    bad = target;
    memcpy(&bad.y, &inf_bits, sizeof bad.y);
    CHECK(change->teleport(owner, human, bad) == SV_INVALID);
    bad = target;
    bad.z = SV_POSITION_LIMIT + 1.0f;
    CHECK(change->teleport(owner, human, bad) == SV_INVALID);
    CHECK(change->teleport(owner, player, target) == SV_NOT_FOUND);
    CHECK(change->teleport(owner, human, target) == SV_OK);
    CHECK(put(owner, pid_bleeding, human, 2) == SV_INVALID && put(owner, pid_bleeding, player, 1) == SV_NOT_FOUND);
    CHECK(put(owner, pid_bleeding, human, 1) == SV_OK && game->human(owner, human, &h) == SV_OK && h.bleeding == 1);
    CHECK(put(owner, pid_bleeding, human, 0) == SV_OK && game->human(owner, human, &h) == SV_OK && h.bleeding == 0);
    CHECK(put(owner, pid_bleeding, human, 1) == SV_OK);
    CHECK(put(owner, pid_stun, human, -1) == SV_INVALID && put(owner, pid_stun, human, 3601) == SV_INVALID);
    CHECK(put(owner, pid_stun, player, 5) == SV_NOT_FOUND);
    CHECK(put(owner, pid_stun, human, 3600) == SV_OK && game->human(owner, human, &h) == SV_OK &&
          h.stun_ticks == 3600);
    CHECK(put(owner, pid_stun, human, 120) == SV_OK);
    CHECK(game->human(owner, human, &h) == SV_OK);
    CHECK(h.position.x == 100.0f && h.position.y == 50.0f && h.position.z == 200.0f && h.health == 80);
    CHECK(change_player_fields(owner));
    CHECK(change_items(owner));
    CHECK(change_objects(owner));
    {
        int bad_line = change_npc(owner);
        if (!bad_line)
            bad_line = vehicle_checks(owner);
        if (!bad_line)
            bad_line = line_checks(owner);
        if (!bad_line)
            bad_line = effect_checks(owner);
        if (!bad_line)
            bad_line = headline_checks(owner);
        if (!bad_line)
            bad_line = move_checks(owner);
        if (!bad_line)
            bad_line = props_checks(owner);
        if (!bad_line)
            bad_line = bone_mass_checks(owner);
        if (!bad_line)
            bad_line = damage_checks(owner);
        if (bad_line) {
            char text[80];
            snprintf(text, sizeof text, "Write check failed at line %d.", bad_line);
            host->log(owner, text);
            return SV_FAILED;
        }
    }
    CHECK(change->kick(owner, human) == SV_NOT_FOUND);
    CHECK(change->kick(owner, player) == SV_OK);
    thread = CreateThread(NULL, 0, write_wrong_thread, NULL, 0, NULL);
    CHECK(thread != NULL);
    CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(thread, &code));
    CloseHandle(thread);
    CHECK(code == 0);
    return host->log(owner, "PUBLIC_WRITE_API_PASS");
}

static SvResult runtime_reads(SvOwner owner)
{
    SvWorldState world = { sizeof world };
    SvPlayerState p = { sizeof p };
    SvHumanState h = { sizeof h };
    SvItemState it = { sizeof it };
    SvObjectState o = { sizeof o };
    SvAccountState a = { sizeof a };
    const uint32_t limits[] = { 0, 256, 512, 1024, 1024, 65536 };
    uint32_t kind, seen = 0;
    CHECK(game->world(owner, &world) == SV_OK);
    CHECK(world.reset_sequence && world.server_active && world.max_players >= 2 && world.max_players <= 128);
    CHECK(world.mode == 3 || world.mode == 4);
    for (kind = SV_ENTITY_PLAYER; kind <= SV_ENTITY_ACCOUNT; ++kind) {
        uint32_t cursor = 0;
        while (cursor < limits[kind]) {
            SvEntity page[16];
            uint32_t count = 0, next = 0, i;
            CHECK(game->entities(owner, kind, cursor, page, 16, &count, &next) == SV_OK);
            CHECK(next > cursor && next <= limits[kind] && next - cursor <= SV_ENTITY_PAGE_MAX);
            for (i = 0; i < count; ++i) {
                SvResult result = SV_FAILED;
                switch (kind) {
                case SV_ENTITY_PLAYER: result = game->player(owner, page[i], &p); break;
                case SV_ENTITY_HUMAN: result = game->human(owner, page[i], &h); break;
                case SV_ENTITY_ITEM: result = game->item(owner, page[i], &it); break;
                case SV_ENTITY_OBJECT: result = game->object(owner, page[i], &o); break;
                case SV_ENTITY_ACCOUNT: result = game->account(owner, page[i], &a); break;
                }
                CHECK(result == SV_OK);
                ++seen;
            }
            cursor = next;
        }
    }
    CHECK(seen > 0);
    return host->log(owner, "PUBLIC_READ_RUNTIME_PASS");
}

static SvResult SV_CALL tick_forward(SvOwner owner, const SvEvent *event);

/* A game event record: count it, and note the tick and whether its human reference is still valid. */
static SvResult game_event(SvOwner owner, const SvEvent *event)
{
    const SvGameEvent *record = (const SvGameEvent *)event;
    SvHumanState h = { sizeof h };
    if (event->kind == SV_EVENT_TIMER) {
        const SvTimerEvent *timer = (const SvTimerEvent *)event;
        SvWorldState world = { sizeof world };
        CHECK(timers_armed && event->size == sizeof *timer);
        CHECK(game->world(owner, &world) == SV_OK && event->tick == world.tick);
        if (timer->id == 10) {
            CHECK(timer_ticks == 0);
            ++timer_once;
        } else if (timer->id == 20) {
            CHECK(timer_ticks == 1 || timer_ticks == 3);
            ++timer_repeat;
            if (timer_repeat == 1)
                CHECK(host->after(owner, 1, 30) == SV_OK);
        } else if (timer->id == 30) {
            CHECK(timer_ticks == 2);
            ++timer_rearm;
        } else {
            return SV_FAILED;
        }
        return SV_OK;
    }
    if (event->kind == SV_EVENT_ACCOUNT_SAVE) {
        const SvAccountSaveEvent *save = (const SvAccountSaveEvent *)event;
        CHECK(event->size == sizeof *save && save->reason <= SV_ACCOUNT_SAVE_DISCONNECT &&
            (save->reason == SV_ACCOUNT_SAVE_DISK ? save->account == 0 : save->account != 0));
        ++account_saves;
        saved_account = save->account;
        saved_reason = save->reason;
        return SV_OK;
    }
    if (event->kind == SV_EVENT_DAMAGE) {
        CHECK(infra_plugin_simulation(owner) == SV_OK);
        /* A decision inside the simulation. The amounts 77, 55, 66, 67, 88 and 5 are the ones that the test program uses. The
         * record is writable, and new_amount is the only field that the fixture writes. */
        SvDamageEvent *damage = (SvDamageEvent *)event;
        SvValue value = { 0 };
        SvObjectState object_state = { sizeof object_state };
        if (event->size != sizeof *damage || damage->reserved || damage->new_amount != damage->amount)
            return SV_FAILED;
        if (damage->amount != 77 && damage->amount != 55 && damage->amount != 66 && damage->amount != 67 &&
            damage->amount != 88 && damage->amount != 5)
            return SV_OK;
        if (damage_log_n < 8) {
            damage_log_source[damage_log_n] = damage->source;
            damage_log_amount[damage_log_n] = (uint32_t)damage->amount;
            ++damage_log_n;
        }
        /* The references must resolve, and a read is allowed inside the decision. */
        if (damage->human && game->human(owner, damage->human, &h) != SV_OK)
            damage_refs_ok = 0;
        if (damage->object && game->object(owner, damage->object, &object_state) != SV_OK)
            damage_refs_ok = 0;
        if (damage->attacker && game->human(owner, damage->attacker, &h) != SV_OK)
            damage_refs_ok = 0;
        if (damage->amount == 88) {
            /* Every call that changes the game or the host is closed. */
            value.i = 5;
            uint32_t random_value = 123;
            damage_guard_ok = host->after(owner, 1, 1) == SV_STATE && host->every(owner, 1, 1) == SV_STATE &&
                host->random(owner, &random_value) == SV_STATE && random_value == 123 && change->message(owner, SV_MESSAGE_SERVER, "late") == SV_STATE &&
                change->sound(owner, 21, (SvVector){ 1.0f, 2.0f, 3.0f }, 1.0f, 1.0f) == SV_STATE &&
                change->world_reset(owner) == SV_STATE && change->vehicle_exit(owner, human, 0) == SV_STATE && props->set(owner, pid_health, human, 0, value) == SV_STATE &&
                props->add(owner, pid_health, human, 0, value) == SV_STATE &&
                host->command(owner, "late", SV_COMMAND_PUBLIC, echo_command) == SV_STATE &&
                host->subscribe(owner, SV_EVENT_TICK, tick_forward) == SV_STATE &&
                props->get(owner, pid_health, human, 0, &value) == SV_OK && host->log(owner, "decision log") == SV_OK;
            return SV_OK;
        }
        if (damage->amount == 77)
            return SV_DENIED;
        if (damage->amount == 55)
            damage->new_amount = 11;
        else if (damage->amount == 66)
            damage->new_amount = -5;
        else if (damage->amount == 67)
            damage->new_amount = SV_DAMAGE_MAX + 1;
        return SV_OK;
    }
    if (event->kind == SV_EVENT_CORE_COMMAND) {
        SvCoreCommandEvent *command = (SvCoreCommandEvent *)event;
        CHECK(event->size == sizeof *command && command->decision == SV_COMMAND_DEFAULT);
        CHECK(command->name[63] == 0 && command->arguments[63] == 0 && command->builtin[15] == 0);
        if (expected_name[0]) {
            CHECK(!strcmp(command->name, expected_name) && !strcmp(command->builtin, expected_builtin));
            expected_name[0] = 0;
        }
        if (!strcmp(command->name, "admin")) CHECK(!command->arguments[0]);
        command->decision = core_mode;
        return SV_OK;
    }
    if (event->kind == SV_EVENT_ADMIN_LOGIN) {
        CHECK(event->size == sizeof(SvAdminLoginEvent));
        return login_denied ? SV_DENIED : SV_OK;
    }
    if (event->kind == SV_EVENT_ADMIN_SUCCESS) {
        const SvAdminLoginEvent *login = (const SvAdminLoginEvent *)event;
        SvPlayerState state = { sizeof state };
        CHECK(event->size == sizeof *login);
        CHECK(game->player(owner, login->player, &state) == SV_OK && state.is_admin);
        ++login_seen;
        return SV_OK;
    }
    if (event->kind == SV_EVENT_CHAT) {
        /* A decision: drop a text that has the word deny. */
        const SvChatEvent *chat = (const SvChatEvent *)event;
        SvPlayerState ps = { sizeof ps };
        if (event->size != sizeof *chat || chat->text[63] != 0)
            return SV_FAILED;
        SvChatEvent *writable = (SvChatEvent *)chat;
        ++seen_chat;
        memcpy(last_chat, chat->text, sizeof last_chat);
        chat_player_ok = game->player(owner, chat->player, &ps) == SV_OK;
        /* The replacement starts equal to the text. */
        if (strcmp(chat->replacement, chat->text))
            return SV_FAILED;
        if (!strncmp(chat->text, "swapbad", 7))
            strcpy(writable->replacement, "bad	text");
        else if (!strncmp(chat->text, "swapempty", 9))
            writable->replacement[0] = 0;
        else if (!strncmp(chat->text, "swaplong", 8)) {
            memset(writable->replacement, 'z', 63);
            writable->replacement[63] = 0;
        } else if (!strncmp(chat->text, "swapfull", 8)) {
            memset(writable->replacement, 'y', 64);
        } else if (!strncmp(chat->text, "swapslash", 9))
            strcpy(writable->replacement, "/admin password");
        else if (!strncmp(chat->text, "swap", 4))
            strcpy(writable->replacement, "swapped");
        if (strstr(chat->text, "deny")) {
            ++seen_chat_denied;
            return SV_DENIED;
        }
        return SV_OK;
    }
    if (event->kind == SV_EVENT_JOIN) {
        /* A decision: drop a player named BANNED. The name needs a ready world, and a plugin that cannot read lets it pass. */
        SvPlayerState ps = { sizeof ps };
        SvAccountState acc = { sizeof acc };
        if (event->size != sizeof *record || record->reserved)
            return SV_FAILED;
        ++seen_join;
        if (game->player(owner, record->player, &ps) != SV_OK)
            return SV_OK;
        if (record->account && game->account(owner, record->account, &acc) != SV_OK)
            return SV_FAILED;
        return strcmp(ps.name, "BANNED") ? SV_OK : SV_DENIED;
    }
    if (event->kind == SV_EVENT_ROUND || event->kind == SV_EVENT_VEHICLE || event->kind == SV_EVENT_SHOT ||
        event->kind == SV_EVENT_OBJECT_GONE || event->kind == SV_EVENT_ITEM) {
        SvObjectState os = { sizeof os };
        SvItemState is = { sizeof is };
        SvHumanState hs = { sizeof hs };
        if (event->size != sizeof *record || record->reserved)
            return SV_FAILED;
        switch (event->kind) {
        case SV_EVENT_ROUND:
            ++seen_round;
            last_round_state = (uint32_t)record->value;
            last_round_number = (uint32_t)record->extra;
            break;
        case SV_EVENT_VEHICLE:
            if (record->extra)
                ++seen_vehicle_in;
            else
                ++seen_vehicle_out;
            if (game->human(owner, record->human, &hs) != SV_OK || game->object(owner, record->object, &os) != SV_OK ||
                record->value < 0 || record->value > 1)
                vehicle_refs_ok = 0;
            break;
        case SV_EVENT_SHOT:
            ++seen_shot;
            shot_ok = game->item(owner, record->item, &is) == SV_OK && is.type == record->value &&
                game->human(owner, record->human, &hs) == SV_OK;
            break;
        case SV_EVENT_OBJECT_GONE:
            ++seen_gone;
            if (record->extra == 9 && record->value == 0)
                gone_color_ok = 1;
            if (game->object(owner, record->object, &os) == SV_OK)
                gone_stale = 0;
            break;
        default:
            if (record->extra)
                ++seen_item_in;
            else
                ++seen_item_out;
            break;
        }
        return SV_OK;
    }
    if (event->size != sizeof *record || record->reserved)
        return SV_FAILED;
    switch (event->kind) {
    case SV_EVENT_SPAWN: ++seen_spawn; break;
    case SV_EVENT_DEATH: ++seen_death; break;
    case SV_EVENT_LEAVE: ++seen_leave; break;
    case SV_EVENT_LOST:
        seen_lost += record->lost;
        spawn_before_lost = seen_spawn;
        break;
    default: ++seen_other;
    }
    if (seen_n < 8 && event->kind != SV_EVENT_LOST) {
        seen_ticks[seen_n] = event->tick;
        ref_ok[seen_n] = record->human ? game->human(owner, record->human, &h) == SV_OK : -1;
        ++seen_n;
    }
    return SV_OK;
}

/* The test program posted a spawn, two deaths and a leave. The second death has a human that is gone. */
/* The first leave event comes from the player that connection_checks makes and deletes, to get a stale reference. It has
 * no body and tick 0. The four events of post_events follow it. */
static int event_checks(void)
{
    return seen_spawn == 1 && seen_death == 2 && seen_leave == 2 && seen_lost == 0 && seen_other == 0 && seen_n == 5 &&
        seen_ticks[0] == 0 && seen_ticks[1] == 11 && seen_ticks[2] == 12 && seen_ticks[3] == 13 && seen_ticks[4] == 14 &&
        ref_ok[0] == -1 && ref_ok[1] == 1 && ref_ok[2] == 1 && ref_ok[3] == -1 && ref_ok[4] == 0;
}

static SvResult SV_CALL tick(SvOwner owner, const SvEvent *event);
/* The same function with the name that the guard test passes to subscribe. */
static SvResult SV_CALL tick_forward(SvOwner owner, const SvEvent *event)
{
    return tick(owner, event);
}

static SvResult SV_CALL tick(SvOwner owner, const SvEvent *event)
{
    if (event->kind == SV_EVENT_EXT(31)) {
        const SvGameEvent *action = (const SvGameEvent *)event;
        CHECK(event->size == sizeof *action);
        return action->value == 7 ? SV_DENIED : SV_OK;
    }
    if (event->kind != SV_EVENT_TICK)
        return game_event(owner, event);
    if (timers_armed)
        ++timer_ticks;
    ++stage;
    if (runtime_probe)
        return stage == 1 ? runtime_reads(owner) : SV_OK;
    if (stage == 1)
        return find_props(owner) ? initial_reads(owner) : SV_FAILED;
    if (stage == 2) {
        SvInventoryState inventory = { sizeof inventory };
        SvItemState it = { sizeof it };
        SvObjectState o = { sizeof o };
        SvHumanState h = { sizeof h };
        inventory.count = 777; it.type = 888; o.type = 999;
        CHECK(game->inventory(owner, human, 0, &inventory) == SV_FAILED && inventory.count == 777);
        CHECK(game->item(owner, item, &it) == SV_FAILED && it.type == 888);
        CHECK(game->object(owner, object, &o) == SV_FAILED && o.type == 999);
        CHECK(game->human(owner, human, &h) == SV_OK && h.vehicle == 0 && h.seat == -1);
    } else if (stage == 3) {
        SvObjectState o = { sizeof o };
        CHECK(game->object(owner, object, &o) == SV_OK && o.driver == 0);
        CHECK(event_checks());
        return write_checks(owner);
    } else if (stage == 4) {
        /* A tick that only delivers the notice events that the write checks of stage 3 queued. */
    } else if (stage == 5) {
        SvPlayerState p = { sizeof p };
        SvHumanState h = { sizeof h };
        SvItemState it = { sizeof it };
        SvObjectState o = { sizeof o };
        SvAccountState a = { sizeof a };
        SvWorldState world = { sizeof world };
        SvEntity page[1] = {0};
        uint32_t count = 777, next = 888;
        /* One spawn from the test program, two from the bots that the write checks made, then the flood of 1024 that fits and 76
         * that does not. */
        CHECK(seen_spawn == 1027 && seen_lost == 76 && spawn_before_lost == 3 && seen_other == 0);
        /* The chat texts that reached the plugin: hello, deny me (dropped), 63 letters and 99 letters cut to 63. */
        CHECK(seen_chat == 10 && seen_chat_denied == 1 && strlen(last_chat) == 63 && last_chat[0] == 'b' && chat_player_ok);
        CHECK(seen_join == 2);
        /* The notice events: three round changes (the last one is the state 3 of the bot check), two seats and four exits, one
         * shot, a vehicle that went, and items. */
        CHECK(seen_round == 3 && last_round_state == 3 && last_round_number == 8);
        CHECK(seen_vehicle_in == 2 && seen_vehicle_out >= 4 && vehicle_refs_ok);
        CHECK(seen_shot == 1 && shot_ok);
        CHECK(seen_gone >= 1 && gone_color_ok && gone_stale);
        CHECK(seen_item_in >= 1 && seen_item_out >= 1);
        /* The decisions of the test program, in order: deny, change, two bad answers, an object change and deny, a vehicle
         * hit with a shooter, and the write guard. */
        CHECK(damage_log_n == 8 && damage_refs_ok && damage_guard_ok);
        CHECK(damage_log_source[0] == SV_DAMAGE_BULLET && damage_log_amount[0] == 77 && damage_log_amount[1] == 55 &&
              damage_log_amount[2] == 66 && damage_log_amount[3] == 67);
        CHECK(damage_log_source[4] == SV_DAMAGE_OBJECT && damage_log_amount[4] == 55 && damage_log_source[5] == SV_DAMAGE_OBJECT &&
              damage_log_amount[5] == 77 && damage_log_source[6] == SV_DAMAGE_VEHICLE && damage_log_amount[6] == 5 &&
              damage_log_source[7] == SV_DAMAGE_BULLET && damage_log_amount[7] == 88);
        CHECK(game->player(owner, player, &p) == SV_NOT_FOUND);
        CHECK(game->human(owner, human, &h) == SV_NOT_FOUND);
        CHECK(game->item(owner, item, &it) == SV_NOT_FOUND);
        CHECK(game->object(owner, object, &o) == SV_NOT_FOUND);
        CHECK(game->account(owner, account, &a) == SV_NOT_FOUND);
        CHECK(game->world(owner, &world) == SV_OK && world.reset_sequence == reset_sequence + 1);
        CHECK(first(owner, SV_ENTITY_PLAYER) != player);
        CHECK(game->entities(owner, SV_ENTITY_ACCOUNT, 0, page, 1, &count, &next) == SV_OK);
        CHECK(count == 0 && next == SV_ENTITY_PAGE_MAX);
        CHECK(game->object(owner, first(owner, SV_ENTITY_OBJECT), &o) == SV_NOT_FOUND);
        host->log(owner, "PUBLIC_READ_API_PASS");
    }
    return SV_OK;
}

SvResult world_fixture_enable(const SvHost *host, SvOwner owner);

static SvResult SV_CALL enable(const SvHost *api, SvOwner owner)
{
    SvWorldState world = { sizeof world };
    const void *table = NULL;
    char mode[4];
    if (!api || api->size < sizeof *api || api->abi != SV_PLUGIN_ABI)
        return SV_INCOMPATIBLE;
    host = api; plugin_owner = owner;
    CHECK(infra_plugin_enable(api, owner) == SV_OK);
    network_allowed = GetEnvironmentVariableA("SV_TEST_NETWORK", mode, sizeof mode) == 1 && mode[0] == '1';
    runtime_probe = GetEnvironmentVariableA("SV_GAME_READ_RUNTIME", mode, sizeof mode) == 1 && mode[0] == '1';
    CHECK(host->get_api(owner, SV_API_GAME_READ, SV_GAME_READ_VERSION, &table) == SV_OK);
    game = (const SvGameRead *)table;
    CHECK(game && game->size == sizeof *game && game->version == SV_GAME_READ_VERSION);
    CHECK(game->world(owner, &world) == SV_STATE);
    CHECK(host->get_api(owner, SV_API_GAME_WRITE, SV_GAME_WRITE_VERSION + 1, &table) == SV_INCOMPATIBLE && table == NULL);
    CHECK(host->get_api(owner, SV_API_GAME_WRITE, SV_GAME_WRITE_VERSION, &table) == SV_OK);
    change = (const SvGameWrite *)table;
    CHECK(change && change->size == sizeof *change && change->version == SV_GAME_WRITE_VERSION);
    CHECK(host->get_api(owner, SV_API_GAME_PROPS, SV_GAME_PROPS_VERSION + 1, &table) == SV_INCOMPATIBLE && table == NULL);
    CHECK(host->get_api(owner, SV_API_GAME_PROPS, SV_GAME_PROPS_VERSION, &table) == SV_OK);
    props = (const SvGameProps *)table;
    CHECK(props && props->size == sizeof *props && props->version == SV_GAME_PROPS_VERSION);
    CHECK(change->message(owner, SV_MESSAGE_SERVER, "before ready") == SV_STATE);
    CHECK(change->world_reset(owner) == SV_STATE);
    {
        uint32_t value = 123;
        CHECK(host->random(owner, &value) == SV_STATE && value == 123);
    }
    CHECK(world_fixture_enable(host, owner) == SV_OK);
    CHECK(host->command(owner, "admin", SV_COMMAND_PUBLIC, echo_command) == SV_INVALID);
    CHECK(host->command(owner, "connectioncheck", SV_COMMAND_LOCAL, connection_command) == SV_OK);
    CHECK(host->command(owner, "corecheck", SV_COMMAND_LOCAL, core_check) == SV_OK);
    CHECK(host->command(owner, "accountsavecheck", SV_COMMAND_LOCAL, account_save_command) == SV_OK);
    CHECK(host->command(owner, "resetcheck", SV_COMMAND_LOCAL, reset_command) == SV_OK);
    CHECK(host->command(owner, "runtimecheck", SV_COMMAND_LOCAL, runtime_command) == SV_OK);
    CHECK(host->command(owner, "echo", SV_COMMAND_PUBLIC, echo_command) == SV_OK);
    CHECK(host->command(owner, "secret", SV_COMMAND_ADMIN, secret_command) == SV_OK);
    CHECK(host->command(owner, "localonly", SV_COMMAND_LOCAL, localonly_command) == SV_OK);
    CHECK(host->command(owner, "npclimit", SV_COMMAND_LOCAL, npclimit_command) == SV_OK);
    CHECK(host->command(owner, "linemark", SV_COMMAND_LOCAL, linemark_command) == SV_OK);
    CHECK(host->command(owner, "madecheck", SV_COMMAND_LOCAL, made_command) == SV_OK);
    CHECK(host->command(owner, "madelate", SV_COMMAND_LOCAL, madelate_command) == SV_OK);
    CHECK(host->get_api(owner, UINT32_MAX, 1, &table) == SV_NOT_FOUND && table == NULL);
    CHECK(host->get_api(owner, SV_API_GAME_READ, UINT32_MAX, &table) == SV_INCOMPATIBLE && table == NULL);
    CHECK(host->get_api(owner, SV_API_GAME_READ, SV_GAME_READ_VERSION, NULL) == SV_INVALID);
    CHECK(host->subscribe(owner, 0x80000000u, tick) == SV_INVALID && host->subscribe(owner, SV_EVENT_TICK | 0x1000000u, tick) == SV_INVALID);
    return host->subscribe(owner, FIXTURE_EVENTS, tick);
}

static void SV_CALL disable(SvOwner owner)
{
    SvWorldState world = { sizeof world };
    host->log(owner, game->world(owner, &world) == SV_STATE ? "STOP_READ_DENIED" : "STOP_READ_FAILURE");
    host->log(owner, change->message(owner, SV_MESSAGE_SERVER, "stopping") == SV_STATE ?
        "STOP_WRITE_DENIED" : "STOP_WRITE_FAILURE");
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin; plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "test.read"); strcpy(plugin->version, "0.1.0");
    plugin->flags = SV_PLUGIN_LIVE; plugin->enable = enable; plugin->disable = disable;
    return SV_OK;
}
