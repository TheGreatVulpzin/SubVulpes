/* The core side of the plugin events: it turns a game index into a reference and posts it. See plugin_events.c. */
#include "plugin_game_events.h"
#include "plugin_host.h"
#include "plugin_entities.h"
#include "plugin_damage.h"
#include "plugin_game_internal.h"
#include "sr_runtime.h"
#include <windows.h>
#include <string.h>

/* The player whose bullet hit the human last, or -1. It lives as long as the human. */
static int32_t last_hit[SR_HUMAN_CAPACITY];

static uint32_t now(void)
{
    return (uint32_t)sr_game.ticks;
}

/* ------------------------------------------------------------ the server log
 * The log shows what the players do. A name or a chat text comes from a client, so each control character becomes "?":
 * a text cannot start a new line or fake a data line with a tab. A bot gives no line, because the bots are many. */

enum { CLEAN_MAX = 80 };

static const char *clean(char *out, const char *text, size_t size)
{
    size_t i = 0;
    for (; i + 1 < size && text[i]; ++i)
        out[i] = (unsigned char)text[i] < 0x20 || (unsigned char)text[i] == 0x7f ? '?' : text[i];
    out[i] = 0;
    return out;
}

static int logged(int player)
{
    return player >= 0 && player < SR_MAX_PLAYER && sr_players[player].active && !sr_players[player].is_bot;
}

/* The players that the log said joined. A player that a ban or a plugin dropped at once did not join, so it does not leave. */
static unsigned char joined[SR_MAX_PLAYER];

/* The kind of the last clients, by address, so the join line can say vanilla or OverRosa. A slot holds the address, the port
 * and the kind in one 64 bit value, because the host thread writes it and the game thread reads it. */
enum { KIND_SLOTS = 32 };
static volatile LONG64 kinds[KIND_SLOTS];
static volatile LONG kind_next;

static LONG64 kind_key(uint32_t ip, uint16_t port, int overrosa)
{
    return (LONG64)((((unsigned long long)ip << 24) | ((unsigned long long)port << 8) | 2u | (overrosa ? 1u : 0u)));
}

void sv_game_note_client(uint32_t ip, uint16_t port, int overrosa)
{
    LONG slot = InterlockedIncrement(&kind_next) % KIND_SLOTS;
    InterlockedExchange64(&kinds[slot], kind_key(ip, port, overrosa));
}

/* 1 when the last client with this address answered as OverRosa. A client that the host never saw is vanilla. */
static int client_is_overrosa(uint32_t ip, uint16_t port)
{
    LONG64 vanilla = kind_key(ip, port, 0), overrosa = kind_key(ip, port, 1);
    int i;
    for (i = 0; i < KIND_SLOTS; i++) {
        LONG64 value = InterlockedCompareExchange64(&kinds[i], 0, 0);
        if (value == overrosa)
            return 1;
        if (value == vanilla)
            return 0;
    }
    return 0;
}

void sv_game_log_join(int player, uint32_t ip, uint16_t port)
{
    char name[CLEAN_MAX];
    if (!logged(player))
        return;
    joined[player] = 1;
    sv_log("%s is joining from %u.%u.%u.%u as %s client", clean(name, sr_players[player].name, sizeof name),
        (unsigned)(ip >> 24), (unsigned)((ip >> 16) & 0xff), (unsigned)((ip >> 8) & 0xff), (unsigned)(ip & 0xff),
        client_is_overrosa(ip, port) ? "an OverRosa" : "a vanilla");
}

void sv_game_log_admin(int player, int success)
{
    char name[CLEAN_MAX];
    if (!logged(player))
        return;
    clean(name, sr_players[player].name, sizeof name);
    if (success)
        sv_log("%s logged in as an admin", name);
    else
        sv_warn("%s failed an admin login", name);
}

/* A chat text that the game sends on. Local is for the people near the body, Phone also goes to the other end of a call,
 * and Dead goes to all players. Local has no tag. */
void sv_game_log_chat(int player, const char *text, int channel)
{
    char name[CLEAN_MAX], line[CLEAN_MAX];
    static const char *const tag[] = { "", "[Phone] ", "[Dead] " };
    if (!logged(player) || !text || channel < SV_CHAT_LOCAL || channel > SV_CHAT_DEAD)
        return;
    sv_log("%s<%s> %s", tag[channel], clean(name, sr_players[player].name, sizeof name), clean(line, text, sizeof line));
}

/* A command that a player typed. The arguments of a plugin command are not logged, because they can hold a secret.
 * The login command shows no argument, because it holds the password. */
void sv_game_log_command(int player, const char *text, int plugin_command)
{
    char name[CLEAN_MAX], line[CLEAN_MAX];
    size_t word;
    if (!logged(player) || !text)
        return;
    clean(line, text, sizeof line);
    word = strcspn(line, " ");
    if (plugin_command || (word == 6 && !strncmp(line, "/admin", 6)))
        line[word] = 0;
    sv_log("%s issued command: %s", clean(name, sr_players[player].name, sizeof name), line);
}

void sv_game_log_kick(const char *name)
{
    char text[CLEAN_MAX];
    sv_log("%s was kicked", clean(text, name, sizeof text));
}

void sv_game_event_spawn(int player, int human)
{
    if (human < 0 || human >= SR_HUMAN_CAPACITY)
        return;
    last_hit[human] = -1;
    sv_damage_reset_human(human);
    if (player < 0 || player >= SR_MAX_PLAYER)
        return;
    sv_events_post(SV_EVENT_SPAWN, now(), sv_entity_at(SV_ENTITY_PLAYER, player), sv_entity_at(SV_ENTITY_HUMAN, human), 0);
}

void sv_game_event_death(int human)
{
    SvEntity killer = 0;
    int owner, player;
    if (human < 0 || human >= SR_HUMAN_CAPACITY)
        return;
    player = sr_humans[human].player_id;
    owner = last_hit[human];
    if (owner >= 0 && owner < SR_MAX_PLAYER && sr_players[owner].active) {
        int body = sr_players[owner].human_id;
        if (body >= 0 && body < SR_HUMAN_CAPACITY && body != human && sr_humans[body].active)
            killer = sv_entity_at(SV_ENTITY_HUMAN, body);
    }
    if (logged(player)) {
        char victim[CLEAN_MAX], by[CLEAN_MAX];
        clean(victim, sr_players[player].name, sizeof victim);
        if (killer && logged(owner))
            sv_log("%s was killed by %s", victim, clean(by, sr_players[owner].name, sizeof by));
        else
            sv_log("%s died", victim);
    }
    if (!sv_plugins_wants(SV_EVENT_DEATH))
        return;
    sv_events_post(SV_EVENT_DEATH, now(), player >= 0 && player < SR_MAX_PLAYER ? sv_entity_at(SV_ENTITY_PLAYER, player) : 0,
        sv_entity_at(SV_ENTITY_HUMAN, human), killer);
}

void sv_game_event_leave(int player)
{
    if (player < 0 || player >= SR_MAX_PLAYER)
        return;
    if (joined[player]) {
        char name[CLEAN_MAX];
        joined[player] = 0;
        sv_log("%s left the game", clean(name, sr_players[player].name, sizeof name));
    }
    sv_events_post(SV_EVENT_LEAVE, now(), sv_entity_at(SV_ENTITY_PLAYER, player), 0, 0);
}

void sv_game_event_account_save(int account, int reason)
{
    SvAccountSaveEvent event = {0};
    if (!sv_plugins_wants(SV_EVENT_ACCOUNT_SAVE))
        return;
    if (reason == SV_ACCOUNT_SAVE_DISCONNECT) {
        event.account = sv_entity_at(SV_ENTITY_ACCOUNT, account);
        if (!event.account)
            return;
    }
    event.reason = (uint32_t)reason;
    event.base.size = sizeof event;
    event.base.kind = SV_EVENT_ACCOUNT_SAVE;
    event.base.tick = now();
    sv_events_post_record(&event.base);
}

void sv_game_event_hit(int human, int owner)
{
    if (human < 0 || human >= SR_HUMAN_CAPACITY)
        return;
    last_hit[human] = owner;
}

static SvEntity player_of(int human)
{
    return human >= 0 && human < SR_HUMAN_CAPACITY ? sv_entity_at(SV_ENTITY_PLAYER, sr_humans[human].player_id) : 0;
}

void sv_game_event_vehicle(int human, int object, int seat, int entered)
{
    if (!sv_plugins_wants(SV_EVENT_VEHICLE) || human < 0 || human >= SR_HUMAN_CAPACITY || object < 0 || object >= SR_OBJECT_CAPACITY)
        return;
    sv_events_post_ex(SV_EVENT_VEHICLE, now(), player_of(human), sv_entity_at(SV_ENTITY_HUMAN, human), 0, 0,
        sv_entity_at(SV_ENTITY_OBJECT, object), seat, entered);
}

/* The rounds left in a gun: the round in the chamber plus the rounds of the magazines in it. */
int sv_game_shot_rounds(int item)
{
    int rounds, i, children;
    if (item < 0 || item >= SR_ITEM_CAPACITY)
        return 0;
    rounds = sr_items[item].ammo;
    children = sr_items[item].num_children;
    if (children > 8)
        children = 8;
    for (i = 0; i < children; ++i) {
        int child = sr_items[item].children[i];
        if (child >= 0 && child < SR_ITEM_CAPACITY && sr_items[child].ammo > 0)
            rounds += sr_items[child].ammo;
    }
    return rounds;
}

void sv_game_event_shot(int item, int human)
{
    if (!sv_plugins_wants(SV_EVENT_SHOT) || item < 0 || item >= SR_ITEM_CAPACITY || human < 0 || human >= SR_HUMAN_CAPACITY)
        return;
    sv_events_post_ex(SV_EVENT_SHOT, now(), player_of(human), sv_entity_at(SV_ENTITY_HUMAN, human), 0,
        sv_entity_at(SV_ENTITY_ITEM, item), 0, sr_items[item].type, sv_game_shot_rounds(item));
}

void sv_game_event_object_gone(int object)
{
    if (!sv_plugins_wants(SV_EVENT_OBJECT_GONE) || object < 0 || object >= SR_OBJECT_CAPACITY)
        return;
    sv_events_post_ex(SV_EVENT_OBJECT_GONE, now(), 0, 0, 0, 0, sv_entity_at(SV_ENTITY_OBJECT, object),
        sr_objects[object].type, sr_objects[object].color);
}

void sv_game_event_item(int item, int human, int slot, int in)
{
    if (!sv_plugins_wants(SV_EVENT_ITEM) || item < 0 || item >= SR_ITEM_CAPACITY || human < 0 || human >= SR_HUMAN_CAPACITY)
        return;
    sv_events_post_ex(SV_EVENT_ITEM, now(), player_of(human), sv_entity_at(SV_ENTITY_HUMAN, human), 0,
        sv_entity_at(SV_ENTITY_ITEM, item), 0, slot, in);
}

/* The state and the number of the round at the last look. The first look only records them. */
static int round_known, round_state, round_number;

void sv_game_event_poll(void)
{
    if (!sv_game_is_ready())
        return;
    if (round_known && (round_state != sr_game.state || round_number != sr_game.round_number)) {
        round_state = sr_game.state;
        round_number = sr_game.round_number;
        /* The states: 1 waiting, 2 playing, 3 ended. */
        if (round_state == 2)
            sv_log("Round %d started", round_number);
        else if (round_state == 3)
            sv_log("Round %d ended", round_number);
        if (sv_plugins_wants(SV_EVENT_ROUND))
            sv_events_post_ex(SV_EVENT_ROUND, now(), 0, 0, 0, 0, 0, round_state, round_number);
    }
    if (!round_known) {
        round_known = 1;
        round_state = sr_game.state;
        round_number = sr_game.round_number;
    }
}

/* Forgets the last look, for a game that starts again. */
void sv_game_event_poll_reset(void)
{
    round_known = 0;
}

/* A replacement of the chat text: 1 to 63 printable ASCII bytes. */
static int replacement_ok(const char *text)
{
    size_t i, length = strnlen(text, 64);
    if (!length || length > 63)
        return 0;
    for (i = 0; i < length; ++i)
        if ((unsigned char)text[i] < 0x20 || (unsigned char)text[i] > 0x7e)
            return 0;
    return 1;
}

int sv_game_chat_denied(int player, char *text)
{
    SvChatEvent event;
    size_t length;
    if (player < 0 || player >= SR_MAX_PLAYER || !text || !sv_plugins_wants(SV_EVENT_CHAT))
        return 0;
    memset(&event, 0, sizeof event);
    event.player = sv_entity_at(SV_ENTITY_PLAYER, player);
    if (!event.player)
        return 0;
    event.base.size = sizeof event;
    event.base.kind = SV_EVENT_CHAT;
    event.base.tick = now();
    length = strnlen(text, sizeof event.text - 1);
    memcpy(event.text, text, length);
    memcpy(event.replacement, event.text, sizeof event.replacement);
    if (sv_plugins_decide(&event.base) == SV_DENIED)
        return 1;
    /* The plugin may have written a new text. The last byte of the record is forced to zero before the check. */
    event.replacement[sizeof event.replacement - 1] = 0;
    if (strcmp(event.replacement, event.text) && replacement_ok(event.replacement)) {
        length = strlen(event.replacement);
        memcpy(text, event.replacement, length);
        text[length] = 0;
    }
    return 0;
}

int sv_game_join_denied(int player)
{
    SvGameEvent event;
    if (player < 0 || player >= SR_MAX_PLAYER || !sv_plugins_wants(SV_EVENT_JOIN))
        return 0;
    memset(&event, 0, sizeof event);
    event.player = sv_entity_at(SV_ENTITY_PLAYER, player);
    event.account = sv_entity_at(SV_ENTITY_ACCOUNT, sr_players[player].account);
    if (!event.player)
        return 0;
    event.base.size = sizeof event;
    event.base.kind = SV_EVENT_JOIN;
    event.base.tick = now();
    return sv_plugins_decide(&event.base) == SV_DENIED;
}
