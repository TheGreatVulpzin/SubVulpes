/* The host module: the server side of the OverRosa API. A game server links it, gives it every UDP
 * packet before the game reads it (host_on_packet), and gives it every HTTP request on the port of
 * the ring (host_http). The module holds the new joins, rings the client, reads the answer, asks
 * the policy of the server what to do, and serves the offer and the files. See docs/host.md and
 * docs/protocol.md.
 *
 * The module needs no game file and no socket. The code that calls it sends the replies. The calls
 * must not run at the same time: a server that calls it from more than one thread takes a lock around
 * each call, except host_scan and host_http_finish (see them). */
#ifndef SR_HOST_H
#define SR_HOST_H

#include <stddef.h>
#include <stdint.h>

#include "host_catalog.h"
#include "host_offer.h"
#include "host_request.h"
#include "wire.h"

#define HOST_MAX_ENTRIES 1024
#define HOST_MAX_RINGS 5
#define HOST_REASON_SIZE 129
#define HOST_ENTRY_LIFE_MS 600000u
/* The limits of the table of peers. An entry stays for 10 minutes, so these count the joins of the last 10
 * minutes, and a server with 128 players needs room for all of them. A network block is a /24 for IPv4 and a
 * /48 for IPv6. "Waiting" means that the handshake is not over: a real peer leaves that state in about a
 * second, and a flood of joins stays in it, so the waiting limits are the small ones. The values can be
 * changed in HostConfig. */
#define HOST_PER_IP 128
#define HOST_PER_BLOCK 128
#define HOST_WAITING_PER_IP 16
#define HOST_WAITING_PER_BLOCK 32

/* The address of a peer. A 4 byte or a 16 byte IP and a port. */
typedef struct HostAddress {
    uint8_t ip[16];
    uint8_t ip_length;
    uint16_t port;
} HostAddress;

/* What the policy of the server can answer. For a client with OverRosa:
 *   ACCEPT  the client gets the offer and joins the game,
 *   IGNORE  the client gets an offer with no mod and joins the game with the default files,
 *   HOLD    the client gets no mod, and its join does not reach the game (the server can send it to
 *           a holding game of its own),
 *   REFUSE  the client gets "incompatible" with the reason of the policy, and its join does not
 *           reach the game.
 * For a vanilla client (no answer to the rings): ACCEPT and IGNORE let the join reach the game, HOLD
 * and REFUSE drop it. A dropped client sees only "Connecting...". */
typedef enum HostDecision { HOST_ACCEPT, HOST_IGNORE, HOST_HOLD, HOST_REFUSE } HostDecision;

typedef struct HostClient {
    /* 1 when the client answered the ring. */
    int overrosa;
    int api;
    uint8_t version[3];
    int can_load_maps;
    HostAddress address;
} HostClient;

/* The policy of the server. It runs once for each client, when the answer arrives or when the rings
 * end. "reason" is a text of the server for a refusal (at most 128 characters). A NULL policy
 * accepts every client. */
typedef HostDecision (*HostPolicy)(void *user, const HostClient *client, char reason[HOST_REASON_SIZE]);

typedef struct HostConfig {
    const HostFs *fs;
    /* The folder with the mod folders, relative to what the fs reads. */
    const char *root;
    uint16_t http_port;
    OfferLimits limits;
    HostPolicy policy;
    void *policy_user;
    const HostPlugin *plugins;
    int plugin_count;
    /* The list of the plugins goes into the offer, unless this is 1. The owner of the server decides. */
    int hide_plugins;
    /* Lines of information about the server (the game mode, the map) and the names of the players that are in
     * the game. The consent screen shows them. The module reads them at each offer, so the server can change
     * the arrays. Text that is too long (a name above 24 bytes, a value above 48, a player above 32) or that is
     * not plain UTF-8 is left out. */
    const HostDetail *details;
    int detail_count;
    const char *const *players;
    int player_count;
    /* The message of the day for the consent screen (UTF-8, at most 256 characters), or NULL. */
    const char *motd;
    /* 1: the scan checks the whole content of each file, with the rules that the client uses to load it. A file
     * that the client would refuse is left out with an issue. The game server sets it. */
    int deep_check;
    /* The path of a PNG for the image of the server (at most 256 KB), as the fs reads it, or NULL. */
    const char *icon_path;
    /* The overrides of the mods: the final required mark and extra download addresses, set by the owner
     * of the server. An override applies to the mod with the same id (no case). A required of -1 keeps the
     * value of mod.ini. An address that names no file or breaks the rules is left out with an issue. */
    const HostModOverride *overrides;
    int override_count;
    /* The limits of the table of peers, or 0 for the default (HOST_PER_IP, HOST_PER_BLOCK, HOST_WAITING_PER_IP and
     * HOST_WAITING_PER_BLOCK). A value is kept between 1 and HOST_MAX_ENTRIES. A server with many players behind
     * one address, for example a LAN party, raises the first two. Keep the waiting limits small. */
    int limit_per_ip;
    int limit_per_block;
    int limit_waiting_per_ip;
    int limit_waiting_per_block;
    /* Fill "out" with "count" bytes from the secure random source of the system. Needed. */
    void (*random)(void *user, uint8_t *out, size_t count);
    void *random_user;
} HostConfig;

typedef struct Host Host;

/* Make the host and scan the mod folder. Return NULL when the config is not complete or the memory
 * fails. A folder with no good mod is not an error: the host then rings nobody (unless the policy is
 * set) and gives every packet to the game. */
Host *host_create(const HostConfig *config);
void host_destroy(Host *host);

/* Scan the mod folder again. A client that asked for an offer before the reload gets 404 for a file and must
 * ask for a new offer. Return the number of mods. */
int host_reload(Host *host);

/* The reload in two steps, for a server that must not stop its game thread: a scan reads and hashes the
 * whole folder, and it can take seconds. host_scan needs no lock and no Host: it reads only the config
 * (the fs, the root, the limits, the message and the image path). Give it the config of host_create with
 * the message and the image path that the server wants now. host_apply puts the result into the host and
 * frees it: take the lock of the module, and it is quick. A NULL scan (the memory failed) changes nothing.
 * Return the number of mods. host_scan_free drops a scan that the server does not apply. */
typedef struct HostScan HostScan;
HostScan *host_scan(const HostConfig *config);
int host_apply(Host *host, HostScan *scan);
void host_scan_free(HostScan *scan);
/* The catalog of a scan that was not applied yet. */
const HostCatalog *host_scan_catalog(const HostScan *scan);

/* The catalog, for the log of the server (the issues say why a mod was left out). */
const HostCatalog *host_catalog(const Host *host);

typedef enum HostVerdict {
    /* Give the packet to the game as usual. */
    HOST_PACKET_GAME,
    /* The host used the packet. The game must not see it. */
    HOST_PACKET_HOST
} HostVerdict;

typedef struct HostReply {
    uint8_t data[WIRE_JOIN_SIZE];
    /* 0 when there is no reply. The caller sends the bytes to the address of the packet. */
    size_t length;
} HostReply;

/* Handle one UDP packet from "from". "now_ms" is a clock in milliseconds that never goes back. A
 * packet that is not a join, a ring or an answer from a peer that the host does not know goes to the
 * game. The reply is never longer than the join that caused it. */
HostVerdict host_on_packet(Host *host, const HostAddress *from, const uint8_t *packet, size_t length,
                           uint64_t now_ms, HostReply *reply);

/* One HTTP request. The caller parses the HTTP text and gives the method, the path, the value of the
 * header X-OverRosa-Session (or NULL) and the body. */
typedef struct HostHttpRequest {
    const char *method;
    const char *path;
    const char *session;
    const unsigned char *body;
    size_t body_length;
    HostAddress from;
} HostHttpRequest;

typedef struct HostHttpReply {
    int status;
    const char *content_type;
    /* A buffer that the caller frees with free(), or NULL. */
    unsigned char *body;
    size_t body_length;
    /* Set by host_http_prepare when the body is a file that host_http_finish still has to read. */
    int pending;
    char file_path[OFFER_PATH_SIZE * 2 + 64];
    size_t file_max;
    size_t file_size;
    char file_sha256[65];
} HostHttpReply;

/* One request. The reply has the status and the body. A request for another path gets 404, a wrong
 * method 405, a missing or wrong session 403, a body that is too big 413 and a body that does not read
 * 400. A file that changed on the disk gets 404. */
void host_http(Host *host, const HostHttpRequest *request, uint64_t now_ms, HostHttpReply *reply);

/* host_http in two steps, for a server that calls the module from more than one thread. The first step
 * reads and writes the state of the module: take the lock of the module. For a file it sets "pending" and
 * fills the path, the size and the hash, and it reads no file. The second step reads the file from the
 * disk and checks it, and it never touches the state of the module: call it with no lock, so a big file
 * does not stop the game thread. The reply stays good after a reload of the catalog. */
void host_http_prepare(Host *host, const HostHttpRequest *request, uint64_t now_ms, HostHttpReply *reply);
void host_http_finish(const Host *host, HostHttpReply *reply);

/* The state of a peer, for tests and for the log. */
typedef enum HostState {
    HOST_STATE_NONE,
    HOST_STATE_WAITING,
    HOST_STATE_READY,
    HOST_STATE_PASSED,
    HOST_STATE_HELD,
    HOST_STATE_REFUSED
} HostState;

HostState host_state(const Host *host, const HostAddress *address);

/* ---- the game packets of slice S2 (docs/protocol.md) ----
 *
 * These calls make a packet for one client. The caller sends the bytes to the address of the client on the game
 * socket. A call returns the length of the packet, or 0 when the client must get no packet: it did not answer the
 * ring with the flag WIRE_ANSWER_GAME_PACKETS (a vanilla client or an older OverRosa), the policy did not accept
 * it, its offer is from an older catalog (after a reload it must join again), its offer has no mod with the key,
 * or a value is outside the limits of wire.h. A key is "<mod id>:<name>", for example "radio:alarm" for the file
 * sound/alarm.wav of the mod "radio". The number of a key is the number that the client gives to the same file,
 * because both count the offered mods in the order of the offer. A client that did not take an optional mod
 * has no file for the number and ignores the packet. A client gets at most WIRE_SOUNDS_PER_SECOND sounds and
 * WIRE_WIDGETS_PER_SECOND widgets in one second: a call above that budget returns 0. */

/* A sound of the sound registry. "place" NULL: the sound plays at the listener. Else it plays at that place in the
 * world. "gain" is from 0 to 1, "pitch" above 0 and up to 2 (1 is the normal speed). */
size_t host_play_sound(Host *host, const HostAddress *to, const char *key, const float place[3], float gain, float pitch,
                       uint64_t now_ms, uint8_t out[WIRE_GAME_PACKET_MAX]);

/* A widget on the screen of the client. "kind" is a WireWidgetKind, "slot" is below WIRE_WIDGET_SLOTS. "tenths"
 * is the time on the screen in tenths of a second (0 only for WIRE_WIDGET_CLEAR). "bar" is the value of a bar
 * (0 up to WIRE_WIDGET_BAR_MAX). "icon" is the key of a picture of the texture registry, for an icon. "text" is
 * printable ASCII, at most 47 characters, or NULL. */
typedef struct HostWidget {
    int kind;
    int slot;
    int tenths;
    int bar;
    const char *icon;
    const char *text;
} HostWidget;

size_t host_show_widget(Host *host, const HostAddress *to, const HostWidget *widget, uint64_t now_ms,
                        uint8_t out[WIRE_GAME_PACKET_MAX]);

#endif /* SR_HOST_H */
