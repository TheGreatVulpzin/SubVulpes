/* The chat of the server: the word filter and the commands of an admin.
 *
 * server_playermessage runs for each chat text of a player. It returns 1 when the text is a
 * command (or the player is muted) and the text must not go to the chat. A text that starts
 * with "/" is a command. A core command needs the admin flag or an allow decision.
 *
 * Administrators receive type 4 replies through the global text buffer (msgbuf).
 * A player that a plugin allows without the admin flag receives private replies.
 * The prefix tests use plain strncmp: "/army" also matches "/arm".
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "events.h"
#include "items.h"
#include "objects.h"
#include "plugin_entities.h"
#include "plugin_host.h"
#include "plugin_game_events.h"
#include "scenario.h"
#include "server.h"
#include "sr_server.h"

#define msgbuf sr_data_message                  /* the scratch text of the game, 64 bytes */
#define filtered_word ((const char *)&sr_data_filtered_word[0])     /* the word that the chat filter replaces */
#define FILTER_LENGTH 6
#define MAX_ADMIN_TRIES 5
#define PHONE_ID 0x1a0a /* phone_id of the phones of an admin (/phone) */

static void say(int recipient, const char *text)
{
    if (recipient >= 0)
        createevent_message_to(0, text, recipient);
    else
        sr_createevent_message(4, text, -1, 0);
}

/* The admin password check. The connection and the player both get the flag. */
static void admin_login(int player, const char *text)
{
    Player *p = &sr_players[player];
    SvAdminLoginEvent event = { { sizeof event, SV_EVENT_ADMIN_LOGIN, 0 }, 0 };
    int i, found = -1;
    if (strncmp(text, "/admin ", 7) != 0)
        return;
    event.player = sv_entity_at(SV_ENTITY_PLAYER, player);
    event.base.tick = (uint32_t)sr_game.ticks;
    if (event.player && sv_plugins_decide(&event.base) == SV_DENIED)
        return;
    if (++p->admin_tries >= MAX_ADMIN_TRIES)
        return;
    if (strcmp(text + 7, sr_option.password) != 0) {
        sv_game_log_admin(player, 0);
        return;
    }
    for (i = 0; i < sr_numofconnections; i++) {
        if (sr_connections[i].player_id == player)
            found = i;
    }
    p->is_admin = 1;
    sv_game_log_admin(player, 1);
    if (found != -1)
        sr_connections[found].is_admin = 1;
    event.base.kind = SV_EVENT_ADMIN_SUCCESS;
    sv_events_post_record(&event.base);
    sprintf(msgbuf, "%s admin", p->name);
    say(-1, msgbuf);
}

/* Match the inherited prefix rules, including prefixes that need a trailing space. */
static const char *core_builtin(const char *text)
{
    static const struct { const char *prefix, *name; } commands[] = {
        { "/hlist", "list" }, { "/list1", "list" }, { "/list2", "list" }, { "/list3", "list" },
        { "/godmode", "godmode" }, { "/heli", "heli" }, { "/phone", "phone" }, { "/arm", "arm" },
        { "/cash", "cash" }, { "/resetgame", "resetgame" }, { "/ban1 ", "ban" },
        { "/give ", "give" }, { "/bany ", "ban" }, { "/bann", "ban" }, { "/kick ", "kick" },
        { "/message ", "message" }, { "/clearkick", "clearkick" }
    };
    size_t i;
    for (i = 0; i < sizeof commands / sizeof commands[0]; ++i)
        if (!strncmp(text, commands[i].prefix, strlen(commands[i].prefix)))
            return commands[i].name;
    return "";
}

static uint32_t core_decision(SvEntity player, const char *text)
{
    SvCoreCommandEvent event = { { sizeof event, SV_EVENT_CORE_COMMAND, 0 }, 0 };
    size_t i = 1, n = 0;
    if (!player || !sv_plugins_wants(SV_EVENT_CORE_COMMAND))
        return SV_COMMAND_DEFAULT;
    event.base.tick = (uint32_t)sr_game.ticks;
    event.player = player;
    while (i < 64 && text[i] && text[i] != ' ' && n < sizeof event.name - 1)
        event.name[n++] = (char)tolower((unsigned char)text[i++]);
    while (i < 64 && text[i] == ' ')
        ++i;
    /* No plugin receives a login password, including command observers. */
    if (strcmp(event.name, "admin") && i < 64) {
        n = strnlen(text + i, 64 - i);
        if (n >= sizeof event.arguments)
            n = sizeof event.arguments - 1;
        memcpy(event.arguments, text + i, n);
    }
    strcpy(event.builtin, core_builtin(text));
    sv_plugins_decide(&event.base);
    return event.decision;
}

/* List the connections from first to last (exclusive): the name and the account. */
static void list_connections(int first, int last, int recipient)
{
    int c;
    for (c = first; c < sr_numofconnections; c++) {
        int pid = sr_connections[c].player_id;
        if (c < last && pid != -1) {
            sprintf(msgbuf, "%s  %d", sr_players[pid].name, sr_players[pid].account);
            say(recipient, msgbuf);
        }
    }
}

/* /phone: remove the phones of the admins and give the player a new one. The phone goes in
 * slot 6 of the human, or stays on the floor when the slot is full. */
static void give_phone(int player)
{
    int i;
    int human = sr_players[player].human_id;
    uint32_t it;
    if (human == -1)
        return;
    for (i = 0; i < SR_ITEM_CAPACITY; i++) {
        Item *item = &sr_items[i];
        if (item->active != 0 && item->type == 0x17 && item->phone_id == PHONE_ID) {
            if (item->linked_item != -1) {
                Item *linked = &sr_items[item->linked_item];
                linked->call_state = 0;
                linked->linked_item = -1;
                linked->info = 0;
                createevent_updateiteminfo((uint32_t)item->linked_item);
            }
            item->time_to_live = 0;
        }
    }
    human = sr_players[player].human_id;
    it = createitem(0x17, &sr_humans[human].bones[0].pos, NULL, sr_humans[human].bones[0].rot);
    human = sr_players[player].human_id;
    if (it >= SR_ITEM_CAPACITY)
        return;
    sr_items[it].phone_id = PHONE_ID;
    if (human == -1) {
        if (sr_items[it].parent_item != -1) {
            item_removeitemlink(it, (uint32_t)sr_items[it].parent_item);
            createevent_updateitem(it);
        } else if (sr_items[it].parent_human != -1) {
            item_removehumanlink(it, sr_items[it].parent_human, sr_items[it].parent_slot);
            createevent_updateitem(it);
        }
    } else {
        InventorySlot *slot = &sr_humans[human].inventory[6];
        if (slot->count < 2 && sr_itemtypes[sr_items[it].type].is_gun == 0) {
            if (sr_items[it].parent_item != -1) {
                item_removeitemlink(it, (uint32_t)sr_items[it].parent_item);
                sr_items[it].parent_item = -1;
            }
            if (sr_items[it].parent_human != -1)
                item_removehumanlink(it, sr_items[it].parent_human, sr_items[it].parent_slot);
            if (slot->count < 8) {
                slot->items[slot->count] = (int)it;
                slot->count++;
                sr_items[it].parent_human = human;
                sr_items[it].parent_slot = 6;
            }
            createevent_updateitem(it);
        }
    }
}

/* /heli: make a helicopter 4 units behind the human. */
static void make_heli(int human)
{
    const Bone *b = &sr_humans[human].bones[0];
    vec3 pos, mat[3];
    pos.x = (float)(b->pos.x - b->rot[2].x * 4.0);
    pos.y = (float)(b->pos.y - b->rot[2].y * 4.0);
    pos.z = (float)(b->pos.z - b->rot[2].z * 4.0);
    memset(mat, 0, sizeof mat);
    mat[0].x = 1.0f;
    mat[1].y = 1.0f;
    mat[2].z = 1.0f;
    createobject(0xb, &pos, NULL, mat, 1);
}

/* /kick NAME: kick the last connection with this name if the kick list has space. */
static void kick_player(const char *name)
{
    int i, found = -1;
    for (i = 0; i < sr_numofconnections; i++) {
        int pid = sr_connections[i].player_id;
        if (pid != -1 && strcmp(name, sr_players[pid].name) == 0)
            found = i;
    }
    if (found != -1 && sr_numofkicked < SR_MAX_KICKEDIP) {
        sv_game_log_kick(name);
        sr_kickedip[sr_numofkicked] = sr_connections[found].ip;
        sr_numofkicked++;
        sr_connections[found].idle_ticks = 0x4b0;
    }
}

/* /give ACCOUNT CASH. The sscanf variables start at -1 and 0, so an input with no number does nothing. */
static void give_cash(const char *args, int recipient)
{
    int a = -1, b = 0, i;
    strcpy(msgbuf, args);
    if (msgbuf[0] == '\0' || sscanf(msgbuf, "%d %d", &a, &b) == -1 || a < 0 || a >= sr_numofaccounts)
        return;
    sr_accounts[a].money += b;
    for (i = 0; i < SR_MAX_PLAYER; i++) {
        if (sr_players[i].active != 0 && sr_players[i].account == a)
            sr_players[i].money += b;
    }
    sprintf(msgbuf, "%s(%d) %d cash", sr_accounts[a].name, a, b);
    say(recipient, msgbuf);
}

/* The commands of an admin. n is the loop counter of the word filter: /bany uses it as the ban
 * time when the text has no number. */
static void admin_commands(int player, const char *text, int n, int recipient)
{
    Player *p = &sr_players[player];
    int i, a;

    if (strncmp(text, "/hlist", 6) == 0) {
        for (i = 0; i < 10; i++) {
            const Human *h = &sr_humans[i];
            if (h->active != 0) {
                if (h->player_id == -1)
                    sprintf(msgbuf, "%d:%d", i, -1);
                else
                    sprintf(msgbuf, "%d:%d %s", i, h->player_id, sr_players[h->player_id].name);
                say(recipient, msgbuf);
            }
        }
    }
    if (strncmp(text, "/list1", 6) == 0)
        list_connections(0, 10, recipient);
    if (strncmp(text, "/list2", 6) == 0 && 10 < sr_numofconnections)
        list_connections(10, 20, recipient);
    if (strncmp(text, "/list3", 6) == 0 && 20 < sr_numofconnections)
        list_connections(20, 0x7fffffff, recipient);
    if (strncmp(text, "/godmode", 8) == 0) {
        p->godmode ^= 1;
        say(recipient, p->godmode == 0 ? "godmode off" : "godmode on");
    }
    if (strncmp(text, "/heli", 5) == 0 && p->human_id != -1)
        make_heli(p->human_id);
    if (strncmp(text, "/phone", 6) == 0)
        give_phone(player);
    if (strncmp(text, "/arm", 4) == 0 && p->human_id != -1)
        scenario_armhuman(p->human_id, 2, 4);
    if (strncmp(text, "/cash", 5) == 0)
        p->money += 100000;
    if (strncmp(text, "/resetgame", 10) == 0)
        sr_serverinfo.reset_request = 1;
    if (strncmp(text, "/ban1 ", 6) == 0) {
        a = -1;
        strcpy(msgbuf, text + 6);
        if (msgbuf[0] != '\0' && sscanf(msgbuf, "%d", &a) != -1 && a >= 0 && a < sr_numofaccounts) {
            sr_serverinfo.ban_candidate = a;
            sprintf(msgbuf, "%s %d ban?", sr_accounts[a].name, a);
            say(recipient, msgbuf);
        }
    }
    if (strncmp(text, "/give ", 6) == 0)
        give_cash(text + 6, recipient);
    if (strncmp(text, "/bany ", 6) == 0) {
        strcpy(msgbuf, text + 6);
        if (msgbuf[0] != '\0' && sscanf(msgbuf, "%d", &n) != -1) {
            a = sr_serverinfo.ban_candidate;
            if (a >= 0 && a < sr_numofaccounts) {
                sr_accounts[a].ban_time = n;
                sprintf(msgbuf, "%s %d banned %d", sr_accounts[a].name, a, n);
                say(recipient, msgbuf);
                sr_serverinfo.ban_candidate = -1;
            }
        }
    }
    if (strncmp(text, "/bann", 5) == 0)
        sr_serverinfo.ban_candidate = -1;
    if (strncmp(text, "/kick ", 6) == 0)
        kick_player(text + 6);
    if (strncmp(text, "/message ", 9) == 0) {
        size_t length = strnlen(text + 9, 64 - 9);
        memcpy(msgbuf, text + 9, length);
        msgbuf[length] = '\0';
        sr_createevent_message(0, msgbuf, -1, 0);
    }
    if (strncmp(text, "/clearkick", 10) == 0)
        sr_numofkicked = 0;
}

/* Filter and handle a chat text of a player. text has 64 bytes. */
int server_playermessage(int player, char *text)
{
    Player *p;
    SvEntity actor;
    int len, n, total;
    uint32_t decision;
    if (player == -1)
        return 0;
    p = &sr_players[player];
    if (p->chat_block > 0)
        return 1;
    text[63] = '\0';
    len = (int)strlen(text);
    if (len > 63)
        len = 63;
    for (n = 0; n < len; n++)
        msgbuf[n] = (char)tolower((unsigned char)text[n]);
    msgbuf[len] = '\0';
    p->orig_text[0] = '\0';
    total = (int)strlen(msgbuf) - 5;
    for (n = 0; n < total; n++) {
        if (strncmp(msgbuf + n, filtered_word, FILTER_LENGTH) == 0) {
            strcpy(p->orig_text, text);
            strcpy(text, "i'm an idiot");
        }
    }
    if (text[0] != '/')
        return sv_game_chat_denied(player, text);
    /* A plugin command comes first. An actor of zero is the local operator, so a player with no
     * reference never reaches the plugins. */
    actor = sv_entity_at(SV_ENTITY_PLAYER, player);
    if (actor != 0 && sv_plugins_command(actor, text)) {
        sv_game_log_command(player, text, 1);
        return 1;
    }
    sv_game_log_command(player, text, 0);
    decision = core_decision(actor, text);
    if (decision == SV_COMMAND_DENY)
        return 1;
    admin_login(player, text);
    if (p->is_admin != 0 || decision == SV_COMMAND_ALLOW)
        admin_commands(player, text, n, p->is_admin ? -1 : player);
    return 1;
}
