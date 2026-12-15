/* The OverRosa host module inside the SubVulpes server.
 *
 * The module answers the rings and serves the offer and the files of the mods (docs/overrosa-base.md).
 * It sees each UDP datagram before the game does (sr_packet_filter), and a thread serves the HTTP
 * requests on the game port. The host code comes from OverRosa (src/overrosa/host), vendored at the
 * pinned commit.
 *
 * The runtime option overrosa_compat in user/overrosa.ini turns this on (0 or 1, default 0). The host
 * also stays off when overrosa/mods has no folder. A build without the host (SV_OVERROSA_COMPAT off)
 * ignores the option.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SV_OVERROSA_COMPAT

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "events.h"
#include "host.h"
#include "host_net.h"
#include "overrosa_glue.h"
#include "packet.h"
#include "plugin_game_events.h"
#include "server.h"
#include "sr_os.h"
#include "sr_runtime.h"
#include "../overrosa/common/assets.h"

#define OPTION_FILE "user/overrosa.ini"
#define MODS_FOLDER "overrosa\\mods"
#define MOTD_FILE "overrosa\\motd.txt"
#define ICON_FILE "overrosa\\icon.png"
#define POLICY_FILE "overrosa\\host.ini"
#define MOTD_MAX 256
#define POLICY_MAX 2048
#define STOP_WAIT_MS 5000
/* The holding game: the text and its limit. The game shows at most 63 characters in one chat line. */
#define HOLD_TEXT_MAX 256
#define HOLD_LINE_MAX 63
#define HOLD_TEXT_DEFAULT "Your client is incompatible with this server. Please download the OverRosa client at https://github.com/TheGreatVulpzin/OverRosa"

/* What the server does with a client. The file overrosa/host.ini sets it. */
typedef struct Policy {
    HostDecision overrosa;
    HostDecision vanilla;
    char refusal[HOST_REASON_SIZE];
    /* 1: a vanilla client that cannot load the map joins the holding game. 0: the server refuses it. */
    int holding;
    /* The chat text of the holding game. The glue wraps it into lines of at most 63 characters. */
    char holding_text[HOLD_TEXT_MAX + 1];
    /* The limits of the HTTP connections (0 is the default of host_net.h). */
    int connections;
    int per_ip;
} Policy;

static Host *g_host;
static CRITICAL_SECTION g_lock;
static int g_lock_ready;
static SOCKET g_tcp = INVALID_SOCKET;
static HostNetPool *g_pool;
static HANDLE g_thread;
static HANDLE g_watcher;
static volatile LONG g_stop;
static HostConfig g_config;
static Policy g_policy;
/* The lines of information on the consent screen. They stay valid for the life of the host. */
static HostDetail g_details[2];
static int g_detail_count;
/* The signature of the mods that the host offers. The mods do not change while the server runs. */
static uint64_t g_catalog_sig;
/* The hash of the map files that the game loaded at start, and 1 when a mod brings map files. */
static char g_world_hash[65];
static int g_world_mods;
/* The player list of the consent screen. The host reads the array at each offer. Off by default. */
static char g_player_names[OFFER_MAX_PLAYERS][32];
static const char *g_player_ptrs[OFFER_MAX_PLAYERS];
static int g_show_players;

/* Every call into the module goes through this lock: the game thread gives the packets, and the HTTP
 * threads give the requests. */
static void lock_module(void *user)
{
    (void)user;
    EnterCriticalSection(&g_lock);
}

static void unlock_module(void *user)
{
    (void)user;
    LeaveCriticalSection(&g_lock);
}

static int word_is(const char *text, const char *word)
{
    return _stricmp(text, word) == 0;
}

static void policy_default(Policy *policy)
{
    policy->overrosa = HOST_ACCEPT;
    policy->vanilla = HOST_ACCEPT;
    policy->holding = 1;
    policy->connections = 0;
    policy->per_ip = 0;
    snprintf(policy->refusal, sizeof policy->refusal, "This server is incompatible with your client.");
    snprintf(policy->holding_text, sizeof policy->holding_text, "%s", HOLD_TEXT_DEFAULT);
}

/* Read host.ini. A line is key=value. The keys are "overrosa" (accept, ignore or refuse: what a client
 * with OverRosa gets), "vanilla" (accept or refuse: what a client without OverRosa gets), "refusal" (the
 * text that a refused client sees), "holding" (1: the holding game of a client without map support, 0:
 * refuse it), "connections" and "connections_per_ip". A line that the reader does not know is left out
 * with a line in the log. A missing file means the default: accept every client and hold it. */
static void policy_read(Policy *policy)
{
    char text[POLICY_MAX + 1], *line, *next;
    FILE *file = fopen(POLICY_FILE, "rb");
    size_t got;

    policy_default(policy);
    if (file == NULL)
        return;
    got = fread(text, 1, POLICY_MAX, file);
    fclose(file);
    text[got] = 0;
    for (line = text; line != NULL && *line != 0; line = next) {
        char *equal, *key, *value, *end;

        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        key = line;
        while (*key == ' ' || *key == '\t')
            key++;
        if (*key == 0 || *key == '\r' || *key == '#' || *key == ';')
            continue;
        equal = strchr(key, '=');
        if (equal == NULL) {
            sv_warn(POLICY_FILE ": a line has no \"=\" and is left out");
            continue;
        }
        *equal = 0;
        value = equal + 1;
        while (*value == ' ' || *value == '\t')
            value++;
        end = value + strlen(value);
        while (end > value && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        end = key + strlen(key);
        while (end > key && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        if (word_is(key, "overrosa")) {
            if (word_is(value, "accept"))
                policy->overrosa = HOST_ACCEPT;
            else if (word_is(value, "ignore"))
                policy->overrosa = HOST_IGNORE;
            else if (word_is(value, "refuse"))
                policy->overrosa = HOST_REFUSE;
            else
                sv_warn(POLICY_FILE ": overrosa must be accept, ignore or refuse. The default stays");
        } else if (word_is(key, "vanilla")) {
            if (word_is(value, "accept"))
                policy->vanilla = HOST_ACCEPT;
            else if (word_is(value, "refuse"))
                policy->vanilla = HOST_REFUSE;
            else
                sv_warn(POLICY_FILE ": vanilla must be accept or refuse. The default stays");
        } else if (word_is(key, "holding")) {
            if (word_is(value, "0") || word_is(value, "1"))
                policy->holding = atoi(value);
            else
                sv_warn(POLICY_FILE ": holding must be 0 or 1. The default stays");
        } else if (word_is(key, "holding_text")) {
            if (value[0] != 0 && strlen(value) < sizeof policy->holding_text && host_text_ok(value))
                strcpy(policy->holding_text, value);
            else
                sv_warn(POLICY_FILE ": holding_text is empty, too long or not plain text. The default stays");
        } else if (word_is(key, "connections") || word_is(key, "connections_per_ip")) {
            int number = atoi(value);
            int *field = word_is(key, "connections") ? &policy->connections : &policy->per_ip;

            if (number >= 1 && number <= HOST_NET_SLOTS)
                *field = number;
            else
                sv_warn(POLICY_FILE ": %s must be from 1 to %d. The default stays", key, HOST_NET_SLOTS);
        } else if (word_is(key, "refusal")) {
            if (value[0] != 0 && strlen(value) < sizeof policy->refusal && host_text_ok(value))
                strcpy(policy->refusal, value);
            else
                sv_warn(POLICY_FILE ": refusal is empty, too long or not plain text. The default stays");
        } else {
            sv_warn(POLICY_FILE ": unknown key %s is left out", key);
        }
    }
}

/* The holding game: a client that cannot load the map joins the game for a few seconds, sees a
 * world, gets a chat message each second and leaves. The owner policy of host.ini still decides
 * whether the client may join at all; the map rule only replaces the refusal of the map. The host
 * drops a join for HOLD, so the glue accepts the client and holds it in the game instead. */
#define HOLD_MAX 16
#define HOLD_MESSAGE_MS 700u
#define HOLD_KICK_MS 30000u
#define HOLD_JOIN_WAIT_MS 15000u

typedef struct Hold {
    uint32_t ip;
    uint16_t port;
    uint64_t added_ms;
    uint64_t joined_ms;
    int player;
    int messages;
    char text[HOLD_TEXT_MAX + 1];
} Hold;

static Hold g_hold[HOLD_MAX];
static int g_hold_count;

/* The address as the game stores it: the bytes of the packet in host order. */
static uint32_t address_ip(const HostAddress *address)
{
    uint32_t ip = 0;

    memcpy(&ip, address->ip, 4);
    return _byteswap_ulong(ip);
}

static Hold *hold_find(uint32_t ip, uint16_t port)
{
    int i;

    for (i = 0; i < g_hold_count; i++)
        if (g_hold[i].ip == ip && g_hold[i].port == port)
            return &g_hold[i];
    return NULL;
}

static void hold_add(const HostAddress *address, uint64_t now, const char *text)
{
    Hold *hold = hold_find(address_ip(address), address->port);
    int i;

    if (hold == NULL) {
        if (g_hold_count < HOLD_MAX) {
            hold = &g_hold[g_hold_count++];
        } else {
            /* The table is full: reuse the oldest entry, which is the closest to its end. */
            hold = &g_hold[0];
            for (i = 1; i < g_hold_count; i++)
                if (g_hold[i].added_ms < hold->added_ms)
                    hold = &g_hold[i];
        }
    }
    memset(hold, 0, sizeof *hold);
    hold->ip = address_ip(address);
    hold->port = address->port;
    hold->added_ms = now;
    hold->player = -1;
    snprintf(hold->text, sizeof hold->text, "%s", text);
}

static void hold_remove(int index)
{
    g_hold[index] = g_hold[--g_hold_count];
}

/* The connection of a held address, or -1. */
static int hold_connection(const Hold *hold, int player)
{
    int i;

    for (i = 0; i < sr_numofconnections; i++) {
        const Connection *c = &sr_connections[i];

        if (c->ip == hold->ip && (uint16_t)c->port == hold->port && c->player_id >= 0 &&
            (player < 0 || c->player_id == player))
            return i;
    }
    return -1;
}

/* A held player keeps no human: it cannot move, hit anything or trade. */
static void hold_unlink_human(int player)
{
    Player *p = &sr_players[player];

    if (p->human_id >= 0 && p->human_id < SR_HUMAN_CAPACITY && sr_humans[p->human_id].player_id == player) {
        sr_humans[p->human_id].player_id = -1;
        p->human_id = -1;
        createevent_updateplayer(player);
    }
}

/* The held client leaves. Only this connection drops; the address stays free for a new join. */
static void hold_kick(const Hold *hold, int player)
{
    int i = hold_connection(hold, player);

    if (i >= 0)
        sr_connections[i].idle_ticks = 0x4b0;
    sv_log("%s was kicked from the holding game", sr_players[player].name);
}

/* Send a text as chat lines of at most 63 characters. The game cuts a longer text, so the glue wraps
 * it at a space and keeps a link whole when it fits. */
static void send_hold_text(int player, const char *text)
{
    while (*text != 0) {
        char line[HOLD_LINE_MAX + 1];
        size_t take, i;

        while (*text == ' ')
            text++;
        if (*text == 0)
            break;
        take = strlen(text);
        if (take > HOLD_LINE_MAX) {
            take = HOLD_LINE_MAX;
            for (i = HOLD_LINE_MAX; i > 0; i--)
                if (text[i] == ' ') {
                    take = i;
                    break;
                }
        }
        memcpy(line, text, take);
        line[take] = 0;
        createevent_message_to(0, line, player);
        text += take;
    }
}

/* One call each tick: find the player of a held address, send the message and kick at the end. */
void overrosa_server_tick(void)
{
    uint64_t now;
    int i;

    if (g_host == NULL)
        return;
    if (g_hold_count == 0)
        return;
    now = GetTickCount64();
    for (i = g_hold_count - 1; i >= 0; i--) {
        Hold *hold = &g_hold[i];
        int player = hold->player;
        int connection = -1;

        if (player < 0) {
            connection = hold_connection(hold, -1);

            if (connection < 0) {
                if (now - hold->added_ms >= HOLD_JOIN_WAIT_MS)
                    hold_remove(i);
                continue;
            }
            player = sr_connections[connection].player_id;
            if (!sr_players[player].active) {
                hold_remove(i);
                continue;
            }
            hold->player = player;
            hold->joined_ms = now;
            hold_unlink_human(player);
            sv_log("Vanilla client %u.%u.%u.%u:%u joined the holding game",
                   hold->ip >> 24, (hold->ip >> 16) & 0xff, (hold->ip >> 8) & 0xff, hold->ip & 0xff,
                   (unsigned)hold->port);
        } else {
            connection = hold_connection(hold, player);
            if (!sr_players[player].active || connection < 0) {
                hold_remove(i);
                continue;
            }
        }
        /* The vanilla client may wait for a state packet before it sends its first input, while the
         * server waits for that input to start the state packets. After the new game packet of the join
         * tick, move the game id of the held connection to the round, so the state packets start. */
        if (connection >= 0 && hold->joined_ms != 0 && hold->joined_ms != now &&
            sr_connections[connection].game_id != sr_game.round_number)
            sr_connections[connection].game_id = sr_game.round_number;
        if (hold->messages == 0 ||
            now - hold->joined_ms >= (uint64_t)(unsigned)hold->messages * HOLD_MESSAGE_MS) {
            send_hold_text(player, hold->text);
            hold->messages++;
        }
        if (now - hold->joined_ms >= HOLD_KICK_MS) {
            hold_kick(hold, player);
            hold_remove(i);
        }
    }
}

/* The module asks this once for each client, with the lock held. A vanilla client is allowed when the
 * owner allows vanilla clients and no mod keeps it out with a map. A vanilla client that is not allowed
 * goes to the holding game or is refused, as host.ini says. An OverRosa client without map support is
 * refused, because the offer would name the map mod that it cannot load. */
static HostDecision policy(void *user, const HostClient *client, char reason[HOST_REASON_SIZE])
{
    int vanilla = !client->overrosa;
    int cannot_load = g_world_mods && (!client->overrosa || !client->can_load_maps);
    int allowed = vanilla && !cannot_load && g_policy.vanilla != HOST_REFUSE;
    HostDecision decision;
    int held = 0;

    (void)user;
    if (allowed) {
        decision = HOST_ACCEPT;
    } else if (!vanilla) {
        decision = cannot_load ? HOST_REFUSE : g_policy.overrosa;
    } else if (g_policy.holding) {
        /* The host drops a HOLD join, so the policy accepts the client and the game holds it. */
        decision = HOST_ACCEPT;
        held = 1;
        hold_add(&client->address, GetTickCount64(), g_policy.holding_text);
    } else {
        decision = HOST_REFUSE;
    }
    if (client->address.ip_length == 4)
        sv_game_note_client((uint32_t)client->address.ip[0] << 24 | (uint32_t)client->address.ip[1] << 16 |
                                (uint32_t)client->address.ip[2] << 8 | client->address.ip[3],
                            client->address.port, client->overrosa);
    /* An accepted client gets its line when it joins, with its name. */
    if (held || decision != HOST_ACCEPT)
        sv_log("%s client %u.%u.%u.%u:%u was %s", client->overrosa ? "OverRosa" : "Vanilla",
               client->address.ip[0], client->address.ip[1], client->address.ip[2], client->address.ip[3],
               (unsigned)client->address.port,
               held ? "sent to the holding game" : decision == HOST_IGNORE ? "ignored" : "refused");
    snprintf(reason, HOST_REASON_SIZE, "%s",
             cannot_load || held ? g_policy.holding_text : g_policy.refusal);
    return decision;
}

/* The filter of recvpacket: the module sees the datagram first. It answers the rings and holds a join
 * until the handshake is over, and the game never sees those packets. */
static int filter(uintptr_t socket, const uint8_t *packet, int length, const void *from, int from_length)
{
    struct sockaddr_in address;
    HostAddress peer;
    HostReply reply;
    HostVerdict verdict;

    if (g_host == NULL || length <= 0 || from_length < (int)sizeof address)
        return 0;
    memcpy(&address, from, sizeof address);
    if (address.sin_family != AF_INET)
        return 0;
    host_net_address(&address, &peer);
    lock_module(NULL);
    verdict = host_on_packet(g_host, &peer, packet, (size_t)length, GetTickCount64(), &reply);
    if (reply.length > 0)
        os_sendto(socket, (const char *)reply.data, (int)reply.length, 0, from, from_length);
    unlock_module(NULL);
    return verdict == HOST_PACKET_HOST;
}

/* The version of the protocol of the peer of a connection of the game (sr_peer_api). */
static int peer_api(uint32_t ip, int port)
{
    HostAddress peer;
    int api;

    if (g_host == NULL)
        return 0;
    memset(&peer, 0, sizeof peer);
    /* The game keeps the address as a number in the order of the host. The host library takes the bytes of the network. */
    peer.ip[0] = (uint8_t)(ip >> 24);
    peer.ip[1] = (uint8_t)(ip >> 16);
    peer.ip[2] = (uint8_t)(ip >> 8);
    peer.ip[3] = (uint8_t)ip;
    peer.ip_length = 4;
    peer.port = (uint16_t)port;
    lock_module(NULL);
    api = host_peer_api(g_host, &peer);
    unlock_module(NULL);
    return api;
}

/* This thread takes the connections. A thread of the pool serves each one (host_net.c), with time limits. */
static DWORD WINAPI http_thread(void *unused)
{
    (void)unused;
    while (!g_stop)
        host_net_pool_poll(g_pool, 100);
    return 0;
}

/* The message of the day comes from a text file, when there is one. The module checks it again. */
static const char *read_motd(char *out)
{
    FILE *file = fopen(MOTD_FILE, "rb");
    size_t got;

    if (file == NULL)
        return NULL;
    got = fread(out, 1, MOTD_MAX, file);
    fclose(file);
    while (got > 0 && (out[got - 1] == '\n' || out[got - 1] == '\r'))
        got--;
    out[got] = 0;
    return got > 0 ? out : NULL;
}

/* The config for the scan: the message and the image as they are now. */
static void scan_config(HostConfig *config, char *motd_text)
{
    *config = g_config;
    config->motd = read_motd(motd_text);
    config->icon_path = GetFileAttributesA(ICON_FILE) != INVALID_FILE_ATTRIBUTES ? ICON_FILE : NULL;
}

/* The lines of information on the consent screen: the server name and the game mode. The players and
 * the plugin list stay off (the defaults of the plan). */
static void details_build(void)
{
    g_detail_count = 0;
    if (sr_serverinfo.name[0] != 0) {
        g_details[g_detail_count].name = "Server";
        g_details[g_detail_count].value = sr_serverinfo.name;
        g_detail_count++;
    }
}

/* Fill the names that the consent screen shows: the players in the game, not the bots. Off by default. */
static void players_update(void)
{
    int i, count = 0;

    for (i = 0; i < OFFER_MAX_PLAYERS; i++)
        g_player_ptrs[i] = NULL;
    if (!g_show_players)
        return;
    for (i = 0; i < 256 && count < OFFER_MAX_PLAYERS; i++)
        if (sr_players[i].active && !sr_players[i].is_bot && sr_players[i].name[0] != 0) {
            snprintf(g_player_names[count], sizeof g_player_names[count], "%s", sr_players[i].name);
            g_player_ptrs[count] = g_player_names[count];
            count++;
        }
}

/* The mod list of the owner: overrosa/mods.ini marks a mod required or optional, and require_all marks
 * every mod. It also names the GitHub address of a mod. The overrides below carry this to the host. */
#define MODS_INI "overrosa\\mods.ini"
#define MODS_INI_MAX 65536
#define MARKS_MAX 64

typedef struct {
    char id[64];
    int required;
} ModMark;

static ModMark g_marks[MARKS_MAX];
static int g_mark_count;
static int g_require_all;
#define GITHUB_MAX 64
static char g_github_id[GITHUB_MAX][64];
static char g_github_base[GITHUB_MAX][256];
static int g_github_count;

static void marks_read(void)
{
    FILE *file = fopen(MODS_INI, "rb");
    char text[MODS_INI_MAX + 1];
    size_t got;
    char *line, *next;

    g_mark_count = 0;
    g_require_all = 0;
    g_github_count = 0;
    if (file == NULL)
        return;
    got = fread(text, 1, MODS_INI_MAX, file);
    fclose(file);
    text[got] = 0;
    for (line = text; line != NULL && *line != 0; line = next) {
        char *equal, *key, *value, *end;
        int required;

        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        key = line;
        while (*key == ' ' || *key == '\t')
            key++;
        if (*key == 0 || *key == '\r' || *key == '#' || *key == ';')
            continue;
        equal = strchr(key, '=');
        if (equal == NULL) {
            sv_warn(MODS_INI ": a line has no \"=\" and is left out");
            continue;
        }
        *equal = 0;
        value = equal + 1;
        while (*value == ' ' || *value == '\t')
            value++;
        end = value + strlen(value);
        while (end > value && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        end = key + strlen(key);
        while (end > key && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        if (word_is(key, "github")) {
            char *space = strchr(value, ' ');

            if (space == NULL || g_github_count >= GITHUB_MAX || space - value >= (int)sizeof g_github_id[0] ||
                strlen(space + 1) >= sizeof g_github_base[0]) {
                sv_warn(MODS_INI ": a github line needs <id> <base>. It is left out");
                continue;
            }
            if (strncmp(space + 1, "https://raw.githubusercontent.com/", 34) != 0 &&
                strncmp(space + 1, "https://github.com/", 19) != 0) {
                sv_warn(MODS_INI ": the github base must be a GitHub address. It is left out");
                continue;
            }
            *space = 0;
            strcpy(g_github_id[g_github_count], value);
            strcpy(g_github_base[g_github_count], space + 1);
            g_github_count++;
            continue;
        }
        if (word_is(key, "require_all")) {
            g_require_all = atoi(value) != 0;
            continue;
        }
        if (word_is(key, "required"))
            required = 1;
        else if (word_is(key, "optional"))
            required = 0;
        else {
            sv_warn(MODS_INI ": unknown key %s is left out", key);
            continue;
        }
        if (value[0] != 0 && strlen(value) < sizeof g_marks[0].id && g_mark_count < MARKS_MAX) {
            strcpy(g_marks[g_mark_count].id, value);
            g_marks[g_mark_count].required = required;
            g_mark_count++;
        } else {
            sv_warn(MODS_INI ": a mod id is empty or too long. It is left out");
        }
    }
}

/* The overrides of the owner for the host: the final required mark of a mod and its GitHub addresses.
 * The host applies them while it scans, so the files of a mod stay as the author wrote them. */
#define OVERRIDES_MAX 64
#define URL_LINE_MAX (OFFER_PATH_SIZE + 256 + 2 + OFFER_PATH_SIZE)

static HostModOverride g_overrides[OVERRIDES_MAX];
static char g_override_id[OVERRIDES_MAX][64];
static char **g_override_lines[OVERRIDES_MAX];
static int g_override_count;

static void overrides_free(void)
{
    int i, j;

    for (i = 0; i < g_override_count; i++) {
        if (g_override_lines[i] != NULL) {
            for (j = 0; j < g_overrides[i].url_count; j++)
                free(g_override_lines[i][j]);
            free(g_override_lines[i]);
        }
        g_override_lines[i] = NULL;
    }
    memset(g_overrides, 0, sizeof g_overrides);
    g_override_count = 0;
}

/* The slot of a mod id. A new slot keeps the required mark of mod.ini. Return -1 when the table is full. */
static int override_slot(const char *id)
{
    int i;

    for (i = 0; i < g_override_count; i++)
        if (_stricmp(g_override_id[i], id) == 0)
            return i;
    if (g_override_count >= OVERRIDES_MAX)
        return -1;
    i = g_override_count++;
    snprintf(g_override_id[i], sizeof g_override_id[i], "%s", id);
    g_overrides[i].id = g_override_id[i];
    g_overrides[i].required = -1;
    return i;
}

/* Give the mod the GitHub address of each of its files: the client tries the address first (offload),
 * then the server. */
static void override_addresses(int slot, const HostMod *mod, const char *base)
{
    char **lines = (char **)calloc((size_t)(mod->file_count > 0 ? mod->file_count : 1), sizeof *lines);
    int i, count = 0;

    if (lines == NULL)
        return;
    for (i = 0; i < mod->file_count; i++) {
        char line[URL_LINE_MAX];
        int length = snprintf(line, sizeof line, "%s %s/%s", mod->files[i].path, base, mod->files[i].path);

        if (length < 0 || (size_t)length >= sizeof line)
            continue;
        lines[count] = _strdup(line);
        if (lines[count] != NULL)
            count++;
    }
    g_override_lines[slot] = lines;
    g_overrides[slot].urls = (const char *const *)lines;
    g_overrides[slot].url_count = count;
}

/* Read overrosa/mods.ini and make the overrides. "base" has the options of the scan. The addresses need the
 * file list of each mod, so a first scan reads it. */
static void overrides_build(const HostConfig *base)
{
    WIN32_FIND_DATAA found;
    HANDLE search;
    int i;

    overrides_free();
    marks_read();
    for (i = 0; i < g_mark_count; i++) {
        int slot = override_slot(g_marks[i].id);

        if (slot >= 0)
            g_overrides[slot].required = g_marks[i].required;
    }
    /* The mark require_all wins over every optional line. */
    if (g_require_all) {
        search = FindFirstFileA(MODS_FOLDER "\\*", &found);
        if (search != INVALID_HANDLE_VALUE) {
            do {
                char ini[MAX_PATH];
                int slot;

                if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == '.')
                    continue;
                snprintf(ini, sizeof ini, MODS_FOLDER "\\%s\\mod.ini", found.cFileName);
                if (GetFileAttributesA(ini) == INVALID_FILE_ATTRIBUTES)
                    continue;
                slot = override_slot(found.cFileName);
                if (slot >= 0)
                    g_overrides[slot].required = 1;
            } while (FindNextFileA(search, &found));
            FindClose(search);
        }
    }
    if (g_github_count > 0) {
        HostConfig config = *base;
        HostScan *scan;

        config.overrides = g_overrides;
        config.override_count = g_override_count;
        scan = host_scan(&config);
        if (scan != NULL) {
            const HostCatalog *catalog = host_scan_catalog(scan);
            int g, m;

            for (g = 0; g < g_github_count; g++)
                for (m = 0; m < catalog->mod_count; m++)
                    if (_stricmp(catalog->mods[m].id, g_github_id[g]) == 0) {
                        int slot = override_slot(g_github_id[g]);

                        if (slot >= 0 && g_override_lines[slot] == NULL)
                            override_addresses(slot, &catalog->mods[m], g_github_base[g]);
                        break;
                    }
            host_scan_free(scan);
        }
    }
}

/* The key of the world that the query reply sends to a client: the account key of the save mixed
 * with the world hash. The client makes its account ids from this key, so a different map gives new
 * accounts. The old accounts stay in the save, and the same map gives the same key again. A mod with
 * no map file does not change it. */
static uint32_t world_key(uint32_t account_key)
{
    uint32_t key = account_key ^ 2166136261u;
    int i;

    for (i = 0; g_world_hash[i] != 0 && i < 64; i++)
        key = (key ^ (unsigned char)g_world_hash[i]) * 16777619u;
    return key != 0 ? key : 1u;
}

/* Make the game read the map of the mods: the city, the buildings and the blocks of a mod replace the
 * files of the game, in the order of the offer. Call it once, before the game loads its map. It does
 * nothing when the option is off or there is no overrosa/mods folder. The map of a running server never
 * changes: a reload that finds other map files keeps the old offer, and the log asks for a restart. */
void overrosa_server_prepare_world(void)
{
    HostConfig config;
    HostScan *scan;
    const HostCatalog *catalog;
    const char *ids[OFFER_MAX_MODS];
    int count, i;
    DWORD attributes = GetFileAttributesA(MODS_FOLDER);

    g_world_hash[0] = 0;
    g_world_mods = 0;
    if (!overrosa_enabled())
        return;
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return;
    memset(&config, 0, sizeof config);
    config.fs = &host_net_fs;
    config.root = MODS_FOLDER;
    config.limits = offer_default_limits();
    config.deep_check = 1;
    overrides_build(&config);
    config.overrides = g_overrides;
    config.override_count = g_override_count;
    scan = host_scan(&config);
    if (scan == NULL)
        return;
    catalog = host_scan_catalog(scan);
    host_catalog_world_hash(catalog, g_world_hash);
    for (count = 0, i = 0; i < catalog->mod_count && count < OFFER_MAX_MODS; i++)
        ids[count++] = catalog->mods[i].folder;
    count = asset_mods_set(ids, count);
    for (i = 0; i < catalog->mod_count; i++)
        if (catalog->mods[i].sim) {
            g_world_mods = 1;
            sv_log("Mod %s brings map files. The server loads them", catalog->mods[i].id);
        }
    if (g_world_mods) {
        sr_world_key_hook = world_key;
        sv_log("The map has its own world key, so a map change gives a new world");
    }
    host_scan_free(scan);
}

/* A number over the mods that the host offers: the ids, the versions and the hash of each file. The
 * same number means the same catalog, so a settings change can apply without a mod change. */
static uint64_t catalog_signature(const HostCatalog *catalog)
{
    uint64_t hash = 1469598103934665603ull;
    int i, j;

    for (i = 0; i < catalog->mod_count; i++) {
        const HostMod *mod = &catalog->mods[i];
        const char *s;

        for (s = mod->id; *s; s++) {
            hash ^= (unsigned char)*s;
            hash *= 1099511628211ull;
        }
        hash ^= 0xffu;
        hash *= 1099511628211ull;
        for (s = mod->version; *s; s++) {
            hash ^= (unsigned char)*s;
            hash *= 1099511628211ull;
        }
        hash ^= 0xffu;
        hash *= 1099511628211ull;
        for (j = 0; j < mod->file_count; j++) {
            for (s = mod->files[j].path; *s; s++) {
                hash ^= (unsigned char)*s;
                hash *= 1099511628211ull;
            }
            hash ^= 0xffu;
            hash *= 1099511628211ull;
            for (s = mod->files[j].sha256; *s; s++) {
                hash ^= (unsigned char)*s;
                hash *= 1099511628211ull;
            }
            hash ^= 0xffu;
            hash *= 1099511628211ull;
        }
    }
    hash ^= (uint64_t)(unsigned)catalog->mod_count;
    hash *= 1099511628211ull;
    return hash;
}

/* The watcher reads the settings again when the message, the image or the policy change. The mods do
 * not change while the server runs: a new, removed or changed mod needs a restart, like a plugin. A
 * change counts when two looks in a row see the same state. */
#define WATCH_STEP_MS 250
#define WATCH_STEPS 4

static uint64_t folder_signature(void)
{
    uint64_t signature = host_net_signature(MOTD_FILE, 0);

    signature = host_net_signature(ICON_FILE, signature);
    return host_net_signature(POLICY_FILE, signature);
}

static void reload(void)
{
    HostConfig config;
    char motd[MOTD_MAX + 1];
    Policy new_policy;
    HostScan *scan;
    const HostCatalog *catalog;

    policy_read(&new_policy);
    scan_config(&config, motd);
    scan = host_scan(&config);
    if (scan == NULL) {
        sv_error("Can't reload the mods. Out of memory. The settings stay");
        return;
    }
    /* The mods do not change while the server runs: a mod that changed needs a restart. */
    if (catalog_signature(host_scan_catalog(scan)) != g_catalog_sig) {
        host_scan_free(scan);
        sv_log("A mod changed. It applies at the next restart");
        return;
    }
    lock_module(NULL);
    g_policy = new_policy;
    sr_wide_allowed = g_policy.vanilla == HOST_REFUSE;
    host_net_pool_limits(g_pool, g_policy.connections, g_policy.per_ip);
    host_apply(g_host, scan);
    catalog = host_catalog(g_host);
    unlock_module(NULL);
}

static DWORD WINAPI watch_thread(void *unused)
{
    uint64_t applied = folder_signature(), pending = applied;

    (void)unused;
    for (;;) {
        uint64_t now;
        int i;

        for (i = 0; i < WATCH_STEPS && !g_stop; i++)
            Sleep(WATCH_STEP_MS);
        if (g_stop)
            return 0;
        now = folder_signature();
        if (now == applied) {
            pending = applied;
        } else if (now == pending) {
            reload();
            applied = now;
        } else {
            pending = now;
        }
        if (g_show_players) {
            lock_module(NULL);
            players_update();
            unlock_module(NULL);
        }
    }
}

/* The value of one key of user/overrosa.ini, or 0. A missing file means 0. */
static int option_int(const char *want)
{
    FILE *file = fopen(OPTION_FILE, "rb");
    /* Room for comments and more keys: a key past the end of the buffer would be lost. */
    char text[1024];
    size_t got;
    char *line, *next;
    int value_int = 0;

    if (file == NULL)
        return 0;
    got = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[got] = 0;
    for (line = text; line != NULL && *line != 0; line = next) {
        char *equal, *key, *value, *end;

        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        key = line;
        while (*key == ' ' || *key == '\t')
            key++;
        if (*key == 0 || *key == '\r' || *key == '#' || *key == ';')
            continue;
        equal = strchr(key, '=');
        if (equal == NULL)
            continue;
        *equal = 0;
        value = equal + 1;
        while (*value == ' ' || *value == '\t')
            value++;
        end = value + strlen(value);
        while (end > value && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        end = key + strlen(key);
        while (end > key && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        if (word_is(key, want))
            value_int = atoi(value);
    }
    return value_int;
}

/* 1 when user/overrosa.ini sets overrosa_compat=1. A missing file means off. */
int overrosa_enabled(void)
{
    return option_int("overrosa_compat") != 0;
}

int overrosa_server_start(uint16_t port)
{
    struct sockaddr_in bind_address;
    char motd[MOTD_MAX + 1];
    const HostCatalog *catalog;
    DWORD attributes = GetFileAttributesA(MODS_FOLDER);
    int i;

    if (g_host != NULL)
        return 1;
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        sv_log("No " MODS_FOLDER " folder. Mods are disabled");
        return 0;
    }
    memset(&g_config, 0, sizeof g_config);
    g_config.fs = &host_net_fs;
    g_config.root = MODS_FOLDER;
    g_config.http_port = port;
    g_config.limits = offer_default_limits();
    /* A file that the client would refuse is not offered. */
    g_config.deep_check = 1;
    g_config.policy = policy;
    g_config.random = host_net_random;
    policy_read(&g_policy);
    /* A server that accepts a client of the original game keeps the tables of the original game. A wide index would
     * keep that client out. */
    sr_wide_allowed = g_policy.vanilla == HOST_REFUSE;
    overrides_build(&g_config);
    g_config.overrides = g_overrides;
    g_config.override_count = g_override_count;
    details_build();
    g_config.details = g_details;
    g_config.detail_count = g_detail_count;
    g_config.hide_plugins = 1;
    g_show_players = option_int("show_players") != 0;
    players_update();
    g_config.players = g_player_ptrs;
    g_config.player_count = OFFER_MAX_PLAYERS;
    scan_config(&g_config, motd);
    /* The module copies the message, so the buffer can go. */
    {
        HostConfig config = g_config;

        g_host = host_create(&config);
    }
    g_config.motd = NULL;
    g_config.icon_path = NULL;
    if (g_host == NULL) {
        sv_error("[OverRosa] Can't start the host module");
        return 0;
    }
    catalog = host_catalog(g_host);
    g_catalog_sig = catalog_signature(catalog);
    for (i = 0; i < catalog->issue_count; i++)
        sv_warn("Mod left out: %s", catalog->issues[i]);
    if (catalog->mod_count > 0) {
        sv_log("[OverRosa] %d mod(s)", catalog->mod_count);
        sv_log("  %-24s  %-10s  %s", "Id", "Version", "Client");
        for (i = 0; i < catalog->mod_count; i++)
            sv_log("  %-24s  %-10s  %s", catalog->mods[i].id, catalog->mods[i].version,
                   catalog->mods[i].required ? "required" : "optional");
    }

    /* The HTTP service has its own socket on the game port (TCP and UDP can share a number). */
    g_tcp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    memset(&bind_address, 0, sizeof bind_address);
    bind_address.sin_family = AF_INET;
    bind_address.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_address.sin_port = htons(port);
    if (g_tcp == INVALID_SOCKET || bind(g_tcp, (struct sockaddr *)&bind_address, sizeof bind_address) != 0 ||
        listen(g_tcp, 128) != 0) {
        sv_error("[OverRosa] Can't open TCP port %u. The host is disabled", (unsigned)port);
        if (g_tcp != INVALID_SOCKET)
            closesocket(g_tcp);
        g_tcp = INVALID_SOCKET;
        host_destroy(g_host);
        g_host = NULL;
        return 0;
    }
    InitializeCriticalSection(&g_lock);
    g_lock_ready = 1;
    g_stop = 0;
    {
        static const HostNetLock lock = {lock_module, unlock_module, NULL};

        g_pool = host_net_pool_create(g_host, g_tcp, &lock, 0);
    }
    if (g_pool != NULL)
        host_net_pool_limits(g_pool, g_policy.connections, g_policy.per_ip);
    g_thread = g_pool != NULL ? CreateThread(NULL, 0, http_thread, NULL, 0, NULL) : NULL;
    if (g_thread == NULL) {
        sv_error("[OverRosa] Can't start the HTTP thread");
        if (g_pool != NULL)
            host_net_pool_close(g_pool, 0);
        g_pool = NULL;
        closesocket(g_tcp);
        g_tcp = INVALID_SOCKET;
        host_destroy(g_host);
        g_host = NULL;
        return 0;
    }
    sr_packet_filter = filter;
    sr_peer_api = peer_api;
    g_watcher = CreateThread(NULL, 0, watch_thread, NULL, 0, NULL);
    if (g_watcher == NULL)
        sv_error("[OverRosa] Can't start the folder watcher");
    return 1;
}

void overrosa_server_stop(void)
{
    int pool_ended = 1;

    if (g_host == NULL)
        return;
    sr_packet_filter = NULL;
    sr_peer_api = NULL;
    g_hold_count = 0;
    InterlockedExchange(&g_stop, 1);
    if (g_watcher != NULL) {
        WaitForSingleObject(g_watcher, 10000);
        CloseHandle(g_watcher);
        g_watcher = NULL;
    }
    if (g_thread != NULL) {
        WaitForSingleObject(g_thread, 5000);
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    if (g_pool != NULL) {
        pool_ended = host_net_pool_close(g_pool, STOP_WAIT_MS);
        g_pool = NULL;
    }
    if (g_tcp != INVALID_SOCKET) {
        closesocket(g_tcp);
        g_tcp = INVALID_SOCKET;
    }
    /* A thread that did not end still uses the module, so the module stays in memory. The process ends soon. */
    if (pool_ended) {
        host_destroy(g_host);
        g_host = NULL;
        if (g_lock_ready) {
            DeleteCriticalSection(&g_lock);
            g_lock_ready = 0;
        }
    }
}

#else /* SV_OVERROSA_COMPAT */

int overrosa_enabled(void)
{
    return 0;
}

void overrosa_server_prepare_world(void)
{
}

void overrosa_server_tick(void)
{
}

int overrosa_server_start(uint16_t port)
{
    (void)port;
    return 0;
}

void overrosa_server_stop(void)
{
}

#endif /* SV_OVERROSA_COMPAT */
