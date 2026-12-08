/* The host module: joins, rings, answers, the policy, and the HTTP calls. */
#include "host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asset_registry.h"
#include "sha256.h"

#define SESSION_HEX 16

typedef struct Entry {
    int used;
    HostAddress address;
    HostState state;
    uint64_t last_ms;
    int rings;
    uint32_t number;
    uint8_t session[WIRE_SESSION_SIZE];
    HostDecision decision;
    char reason[HOST_REASON_SIZE];
    unsigned offered_mask;
    unsigned offered_version;
    /* The flags of the answer of the client (WIRE_ANSWER_...). */
    uint8_t answer_flags;
    /* The game packets of the budget second that started at budget_ms (WIRE_SOUNDS_PER_SECOND and
     * WIRE_WIDGETS_PER_SECOND). */
    uint64_t budget_ms;
    int budget_sounds;
    int budget_widgets;
    /* The bucket of the network block of the address (see block_bucket). */
    uint16_t bucket;
} Entry;

/* What a scan of the mod folder finds: the catalog, the image of the server and its message. A scan needs no
 * Host, so a server can do it in a thread of its own and take the result in with host_apply. */
struct HostScan {
    HostCatalog catalog;
    char icon_sha256[65];
    uint32_t icon_size;
    char icon_path[OFFER_PATH_SIZE];
    char motd[OFFER_MOTD_SIZE];
};

struct Host {
    HostConfig config;
    HostCatalog catalog;
    unsigned catalog_version;
    /* The image of the server, when the file is a good PNG. */
    char icon_sha256[65];
    uint32_t icon_size;
    char icon_path[OFFER_PATH_SIZE];
    char motd[OFFER_MOTD_SIZE];
    /* A secret number for the hash of the network blocks, so a peer cannot choose a block that shares a bucket with another. */
    uint32_t block_key;
    int limit_ip, limit_block, limit_waiting_ip, limit_waiting_block;
    Entry entries[HOST_MAX_ENTRIES];
    /* The registries of the last set of offered mods that a game packet used. Most clients get the same mods,
     * so the host builds them again only when the catalog or the set changes. */
    int registry_ready;
    unsigned registry_version;
    unsigned registry_mask;
    AssetRegistry registries[ASSET_KIND_COUNT];
};

#define BLOCK_BUCKETS 1024

/* ---- create, destroy, reload ---- */

/* Read the image of the server and its message. A file that is not a good PNG, or a text that is not
 * plain UTF-8, is left out and the catalog says why. */
static void load_info(const HostConfig *config, HostScan *scan)
{
    unsigned char *data;
    size_t size = 0;

    scan->icon_sha256[0] = 0;
    scan->icon_size = 0;
    scan->icon_path[0] = 0;
    scan->motd[0] = 0;
    if (config->motd != NULL && config->motd[0] != 0) {
        if (strlen(config->motd) < sizeof scan->motd && host_text_ok(config->motd))
            strcpy(scan->motd, config->motd);
        else if (scan->catalog.issue_count < HOST_MAX_ISSUES)
            snprintf(scan->catalog.issues[scan->catalog.issue_count++], HOST_ISSUE_SIZE,
                     "the message of the day is too long or is not plain UTF-8, and is left out");
    }
    if (config->icon_path == NULL || config->icon_path[0] == 0)
        return;
    data = strlen(config->icon_path) >= sizeof scan->icon_path
               ? NULL
               : config->fs->read_file(config->fs->context, config->icon_path, OFFER_ICON_MAX, &size);
    if (data != NULL && size > 0 && size <= OFFER_ICON_MAX && size >= 8 &&
        memcmp(data, "\x89PNG\x0d\x0a\x1a\x0a", 8) == 0) {
        sha256_buffer(data, size, scan->icon_sha256);
        scan->icon_size = (uint32_t)size;
        strcpy(scan->icon_path, config->icon_path);
    } else if (scan->catalog.issue_count < HOST_MAX_ISSUES) {
        snprintf(scan->catalog.issues[scan->catalog.issue_count++], HOST_ISSUE_SIZE,
                 "the image of the server is missing, above 256 KB or not a PNG, and is left out");
    }
    free(data);
}

HostScan *host_scan(const HostConfig *config)
{
    HostScan *scan;
    OfferLimits limits;

    if (config == NULL || config->fs == NULL || config->fs->list == NULL || config->fs->read_file == NULL ||
        config->root == NULL)
        return NULL;
    scan = calloc(1, sizeof *scan);
    if (scan == NULL)
        return NULL;
    limits = config->limits.file == 0 ? offer_default_limits() : config->limits;
    host_catalog_scan_deep(&scan->catalog, config->fs, config->root, &limits, config->deep_check,
                           config->overrides, config->override_count);
    load_info(config, scan);
    return scan;
}

const HostCatalog *host_scan_catalog(const HostScan *scan)
{
    return scan == NULL ? NULL : &scan->catalog;
}

void host_scan_free(HostScan *scan)
{
    if (scan == NULL)
        return;
    host_catalog_free(&scan->catalog);
    free(scan);
}

int host_apply(Host *host, HostScan *scan)
{
    int count;

    if (scan == NULL)
        return host->catalog.mod_count;
    host_catalog_free(&host->catalog);
    host->catalog = scan->catalog;
    memcpy(host->icon_sha256, scan->icon_sha256, sizeof host->icon_sha256);
    host->icon_size = scan->icon_size;
    memcpy(host->icon_path, scan->icon_path, sizeof host->icon_path);
    memcpy(host->motd, scan->motd, sizeof host->motd);
    host->catalog_version++;
    count = host->catalog.mod_count;
    free(scan);
    return count;
}

int host_reload(Host *host)
{
    HostConfig config = host->config;

    /* The message that the host holds now, because the pointer of the first config can be gone. */
    config.motd = host->motd;
    return host_apply(host, host_scan(&config));
}

/* A limit of the config: 0 is the default, and any value stays between 1 and the size of the table. */
static int limit_value(int wanted, int fallback)
{
    if (wanted == 0)
        return fallback;
    if (wanted < 1)
        return 1;
    return wanted > HOST_MAX_ENTRIES ? HOST_MAX_ENTRIES : wanted;
}

Host *host_create(const HostConfig *config)
{
    Host *host;

    if (config == NULL || config->fs == NULL || config->fs->list == NULL || config->fs->read_file == NULL ||
        config->root == NULL || config->random == NULL || config->plugin_count < 0 ||
        config->plugin_count > OFFER_MAX_PLUGINS || (config->plugin_count > 0 && config->plugins == NULL))
        return NULL;
    host = calloc(1, sizeof *host);
    if (host == NULL)
        return NULL;
    host->config = *config;
    if (host->config.limits.file == 0)
        host->config.limits = offer_default_limits();
    host->config.random(host->config.random_user, (uint8_t *)&host->block_key, sizeof host->block_key);
    host->limit_ip = limit_value(config->limit_per_ip, HOST_PER_IP);
    host->limit_block = limit_value(config->limit_per_block, HOST_PER_BLOCK);
    host->limit_waiting_ip = limit_value(config->limit_waiting_per_ip, HOST_WAITING_PER_IP);
    host->limit_waiting_block = limit_value(config->limit_waiting_per_block, HOST_WAITING_PER_BLOCK);
    host_apply(host, host_scan(&host->config));
    return host;
}

void host_destroy(Host *host)
{
    if (host == NULL)
        return;
    host_catalog_free(&host->catalog);
    free(host);
}

const HostCatalog *host_catalog(const Host *host)
{
    return &host->catalog;
}

/* ---- the table of peers ---- */

static int same_ip(const HostAddress *a, const HostAddress *b)
{
    return a->ip_length == b->ip_length && memcmp(a->ip, b->ip, a->ip_length) == 0;
}

static int same_address(const HostAddress *a, const HostAddress *b)
{
    return a->port == b->port && same_ip(a, b);
}

/* Say if an entry has had no packet for too long. A clock that goes back never makes an entry old. */
static int too_old(const Entry *entry, uint64_t now_ms)
{
    return now_ms > entry->last_ms && now_ms - entry->last_ms > HOST_ENTRY_LIFE_MS;
}

/* The entry of an address, or NULL. An entry that is too old is dropped. */
static Entry *find_entry(Host *host, const HostAddress *address, uint64_t now_ms)
{
    int i;

    for (i = 0; i < HOST_MAX_ENTRIES; i++) {
        Entry *entry = &host->entries[i];

        if (!entry->used || !same_address(&entry->address, address))
            continue;
        if (too_old(entry, now_ms)) {
            memset(entry, 0, sizeof *entry);
            return NULL;
        }
        return entry;
    }
    return NULL;
}

/* The length in bytes of the network block of an address: a /24 for IPv4 and a /48 for IPv6. */
static size_t block_length(const HostAddress *a)
{
    size_t n = a->ip_length > 16 ? 16 : a->ip_length;

    return n == 4 ? 3 : n == 16 ? 6 : n;
}

static int same_block(const HostAddress *a, const HostAddress *b)
{
    return a->ip_length == b->ip_length && memcmp(a->ip, b->ip, block_length(a)) == 0;
}

/* A keyed hash of the network block, for the count of entries of each block. */
static unsigned block_bucket(const Host *host, const HostAddress *a)
{
    uint32_t hash = host->block_key ^ 2166136261u;
    size_t i, n = block_length(a);

    for (i = 0; i < n; i++)
        hash = (hash ^ a->ip[i]) * 16777619u;
    return hash % BLOCK_BUCKETS;
}

/* Say if the handshake of an entry is not over. */
static int is_waiting(const Entry *entry)
{
    return entry->state == HOST_STATE_WAITING;
}

/* Make an entry for a new address. A peer gets none when its IP or its network block has too many entries, or
 * too many that are still waiting. When the table is full, an entry of the block with the most entries goes: one
 * that has finished its handshake first, then the oldest. A flood from a few blocks drops its own entries and not
 * the entries of other peers. */
static Entry *new_entry(Host *host, const HostAddress *address, uint64_t now_ms)
{
    uint16_t counts[BLOCK_BUCKETS];
    Entry *victim = NULL, *free_slot = NULL;
    int i, same = 0, in_block = 0, waiting_same = 0, waiting_block = 0;

    memset(counts, 0, sizeof counts);
    for (i = 0; i < HOST_MAX_ENTRIES; i++) {
        Entry *entry = &host->entries[i];

        if (!entry->used) {
            if (free_slot == NULL)
                free_slot = entry;
            continue;
        }
        if (too_old(entry, now_ms)) {
            memset(entry, 0, sizeof *entry);
            if (free_slot == NULL)
                free_slot = entry;
            continue;
        }
        counts[entry->bucket]++;
        if (same_ip(&entry->address, address)) {
            same++;
            if (is_waiting(entry))
                waiting_same++;
        }
        if (same_block(&entry->address, address)) {
            in_block++;
            if (is_waiting(entry))
                waiting_block++;
        }
    }
    if (same >= host->limit_ip || in_block >= host->limit_block || waiting_same >= host->limit_waiting_ip ||
        waiting_block >= host->limit_waiting_block)
        return NULL;
    if (free_slot == NULL) {
        for (i = 0; i < HOST_MAX_ENTRIES; i++) {
            Entry *entry = &host->entries[i];

            if (victim == NULL || counts[entry->bucket] > counts[victim->bucket]) {
                victim = entry;
            } else if (counts[entry->bucket] == counts[victim->bucket]) {
                if (is_waiting(victim) && !is_waiting(entry))
                    victim = entry;
                else if (is_waiting(victim) == is_waiting(entry) && entry->last_ms < victim->last_ms)
                    victim = entry;
            }
        }
        free_slot = victim;
    }
    memset(free_slot, 0, sizeof *free_slot);
    free_slot->used = 1;
    free_slot->address = *address;
    free_slot->bucket = (uint16_t)block_bucket(host, address);
    free_slot->state = HOST_STATE_WAITING;
    free_slot->last_ms = now_ms;
    host->config.random(host->config.random_user, (uint8_t *)&free_slot->number, sizeof free_slot->number);
    host->config.random(host->config.random_user, free_slot->session, sizeof free_slot->session);
    return free_slot;
}

HostState host_state(const Host *host, const HostAddress *address)
{
    int i;

    for (i = 0; i < HOST_MAX_ENTRIES; i++)
        if (host->entries[i].used && same_address(&host->entries[i].address, address))
            return host->entries[i].state;
    return HOST_STATE_NONE;
}

/* ---- the policy ---- */

static int active(const Host *host)
{
    return host->catalog.mod_count > 0 || host->config.policy != NULL;
}

/* Ask the policy for a client and keep the answer in the entry. */
static void decide(Host *host, Entry *entry, int overrosa, const WireAnswer *answer)
{
    HostClient client;
    char reason[HOST_REASON_SIZE] = "";

    memset(&client, 0, sizeof client);
    client.overrosa = overrosa;
    client.address = entry->address;
    if (overrosa) {
        client.api = answer->api < WIRE_API ? answer->api : WIRE_API;
        memcpy(client.version, answer->client, 3);
        client.can_load_maps = (answer->flags & WIRE_ANSWER_CAN_LOAD_MAPS) != 0;
    }
    entry->decision = host->config.policy != NULL
                          ? host->config.policy(host->config.policy_user, &client, reason)
                          : HOST_ACCEPT;
    if (entry->decision != HOST_ACCEPT && entry->decision != HOST_IGNORE && entry->decision != HOST_HOLD &&
        entry->decision != HOST_REFUSE)
        entry->decision = HOST_REFUSE;
    reason[HOST_REASON_SIZE - 1] = 0;
    memcpy(entry->reason, reason, sizeof entry->reason);
}

static int lets_in(HostDecision decision)
{
    return decision == HOST_ACCEPT || decision == HOST_IGNORE;
}

/* ---- the UDP packets ---- */

static void ring_make(const Host *host, const Entry *entry, HostReply *reply)
{
    WireRing ring;

    ring.api = WIRE_API;
    ring.flags = host->catalog.mod_count > 0 ? WIRE_RING_HAS_MODS : 0;
    ring.number = entry->number;
    memcpy(ring.session, entry->session, WIRE_SESSION_SIZE);
    ring.http_port = host->config.http_port;
    wire_ring_write(reply->data, &ring);
    reply->length = WIRE_RING_SIZE;
}

static HostVerdict on_join(Host *host, const HostAddress *from, uint64_t now_ms, HostReply *reply)
{
    Entry *entry = find_entry(host, from, now_ms);

    if (entry == NULL) {
        entry = new_entry(host, from, now_ms);
        if (entry == NULL)
            return HOST_PACKET_HOST;
    }
    entry->last_ms = now_ms;
    switch (entry->state) {
    case HOST_STATE_WAITING:
        if (entry->rings < HOST_MAX_RINGS) {
            entry->rings++;
            ring_make(host, entry, reply);
            return HOST_PACKET_HOST;
        }
        /* The rings are over and no answer came: a vanilla client. */
        decide(host, entry, 0, NULL);
        entry->state = lets_in(entry->decision) ? HOST_STATE_PASSED
                       : entry->decision == HOST_HOLD ? HOST_STATE_HELD
                                                      : HOST_STATE_REFUSED;
        return lets_in(entry->decision) ? HOST_PACKET_GAME : HOST_PACKET_HOST;
    case HOST_STATE_READY:
        return lets_in(entry->decision) ? HOST_PACKET_GAME : HOST_PACKET_HOST;
    case HOST_STATE_PASSED:
        return HOST_PACKET_GAME;
    default:
        return HOST_PACKET_HOST;
    }
}

static void on_answer(Host *host, const HostAddress *from, const uint8_t *packet, size_t length, uint64_t now_ms)
{
    WireAnswer answer;
    Entry *entry;

    if (!wire_answer_read(packet, length, &answer))
        return;
    entry = find_entry(host, from, now_ms);
    if (entry == NULL || entry->state != HOST_STATE_WAITING || entry->rings == 0 || answer.number != entry->number ||
        memcmp(answer.session, entry->session, WIRE_SESSION_SIZE) != 0)
        return;
    entry->last_ms = now_ms;
    entry->answer_flags = answer.flags;
    decide(host, entry, 1, &answer);
    entry->state = HOST_STATE_READY;
}

HostVerdict host_on_packet(Host *host, const HostAddress *from, const uint8_t *packet, size_t length,
                           uint64_t now_ms, HostReply *reply)
{
    int type = wire_type(packet, length);
    Entry *entry;

    reply->length = 0;
    if (type < 0 || !active(host))
        return HOST_PACKET_GAME;
    /* These packets go only from a server to a client. The game must not see one that a peer sends. */
    if (type == WIRE_TYPE_RING || type == WIRE_TYPE_SOUND_AT || type == WIRE_TYPE_SOUND_TO || type == WIRE_TYPE_WIDGET)
        return HOST_PACKET_HOST;
    if (type == WIRE_TYPE_ANSWER) {
        on_answer(host, from, packet, length, now_ms);
        return HOST_PACKET_HOST;
    }
    if (type == WIRE_TYPE_JOIN) {
        if (length != WIRE_JOIN_SIZE)
            return HOST_PACKET_GAME;
        return on_join(host, from, now_ms, reply);
    }
    entry = find_entry(host, from, now_ms);
    if (entry == NULL)
        return HOST_PACKET_GAME;
    entry->last_ms = now_ms;
    return entry->state == HOST_STATE_HELD || entry->state == HOST_STATE_REFUSED ? HOST_PACKET_HOST : HOST_PACKET_GAME;
}

/* ---- the game packets of slice S2 ---- */

/* The registry of a kind for the mods that a client got in its offer, or NULL when the client cannot get a game
 * packet: it did not tell the host that it reads them, it did not finish the handshake, the policy did not accept
 * it, or its offer is from an older catalog. The numbers come from the offered mods in the order of the offer,
 * as on the client (asset_core_session_order). */
static const AssetRegistry *client_registry(Host *host, const HostAddress *to, int kind, uint64_t now_ms, Entry **found)
{
    Entry *entry = find_entry(host, to, now_ms);
    AssetRegistryMod mods[OFFER_MAX_MODS];
    int m, count = 0, k;

    if (entry == NULL || entry->state != HOST_STATE_READY || entry->decision != HOST_ACCEPT ||
        !(entry->answer_flags & WIRE_ANSWER_GAME_PACKETS) || entry->offered_version != host->catalog_version ||
        kind < 0 || kind >= ASSET_KIND_COUNT)
        return NULL;
    *found = entry;
    if (host->registry_ready && host->registry_version == host->catalog_version &&
        host->registry_mask == entry->offered_mask)
        return &host->registries[kind];
    for (m = 0; m < host->catalog.mod_count && m < OFFER_MAX_MODS; m++) {
        const HostMod *mod = &host->catalog.mods[m];

        if (!(entry->offered_mask & (1u << m)))
            continue;
        mods[count].id = mod->id;
        mods[count].paths = mod->files;
        mods[count].stride = sizeof *mod->files;
        mods[count].count = mod->file_count;
        count++;
    }
    /* A registry that refuses the offer stays empty, as on the client: then no key of its kind resolves. */
    for (k = 0; k < ASSET_KIND_COUNT; k++)
        asset_registry_build(&host->registries[k], k, mods, count);
    host->registry_ready = 1;
    host->registry_version = host->catalog_version;
    host->registry_mask = entry->offered_mask;
    return &host->registries[kind];
}

/* Take one packet of the budget of a client. Return 0 when the second has no room left. A clock that goes back
 * starts a new second. */
static int budget_take(Entry *entry, int sound, uint64_t now_ms)
{
    if (now_ms < entry->budget_ms || now_ms - entry->budget_ms >= WIRE_BUDGET_MS) {
        entry->budget_ms = now_ms;
        entry->budget_sounds = 0;
        entry->budget_widgets = 0;
    }
    if (sound) {
        if (entry->budget_sounds >= WIRE_SOUNDS_PER_SECOND)
            return 0;
        entry->budget_sounds++;
    } else {
        if (entry->budget_widgets >= WIRE_WIDGETS_PER_SECOND)
            return 0;
        entry->budget_widgets++;
    }
    return 1;
}

size_t host_play_sound(Host *host, const HostAddress *to, const char *key, const float place[3], float gain, float pitch,
                       uint64_t now_ms, uint8_t out[WIRE_GAME_PACKET_MAX])
{
    const AssetRegistry *registry;
    Entry *entry = NULL;
    WireSound sound;
    size_t length;
    int number, i;

    if (host == NULL || to == NULL || key == NULL || out == NULL)
        return 0;
    registry = client_registry(host, to, ASSET_KIND_SOUND, now_ms, &entry);
    number = registry != NULL ? asset_registry_find_key(registry, key) : -1;
    if (number < 0)
        return 0;
    memset(&sound, 0, sizeof sound);
    sound.sound = (uint16_t)number;
    sound.at_place = place != NULL;
    for (i = 0; place != NULL && i < 3; i++)
        sound.place[i] = place[i];
    sound.gain = gain;
    sound.pitch = pitch;
    /* The budget counts only a packet that the writer takes. */
    length = wire_sound_write(out, WIRE_GAME_PACKET_MAX, &sound);
    return length > 0 && budget_take(entry, 1, now_ms) ? length : 0;
}

size_t host_show_widget(Host *host, const HostAddress *to, const HostWidget *widget, uint64_t now_ms,
                        uint8_t out[WIRE_GAME_PACKET_MAX])
{
    WireWidget wire;
    Entry *entry = NULL;
    size_t length;

    if (host == NULL || to == NULL || widget == NULL || out == NULL || widget->kind < 0 ||
        widget->kind >= WIRE_WIDGET_KIND_COUNT || widget->slot < 0 || widget->slot >= WIRE_WIDGET_SLOTS ||
        widget->tenths < 0 || widget->tenths > WIRE_WIDGET_TENTHS_MAX || widget->bar < 0 ||
        widget->bar > WIRE_WIDGET_BAR_MAX)
        return 0;
    memset(&wire, 0, sizeof wire);
    wire.kind = (uint8_t)widget->kind;
    wire.slot = (uint8_t)widget->slot;
    wire.tenths = (uint16_t)widget->tenths;
    if (widget->text != NULL) {
        length = strlen(widget->text);
        if (length >= WIRE_WIDGET_TEXT_SIZE)
            return 0;
        memcpy(wire.text, widget->text, length);
    }
    if (widget->kind == WIRE_WIDGET_BAR)
        wire.value = (uint16_t)widget->bar;
    if (widget->kind == WIRE_WIDGET_ICON) {
        const AssetRegistry *registry = client_registry(host, to, ASSET_KIND_TEXTURE, now_ms, &entry);
        int number = registry != NULL && widget->icon != NULL ? asset_registry_find_key(registry, widget->icon) : -1;

        if (number < 0)
            return 0;
        wire.value = (uint16_t)number;
    } else if (client_registry(host, to, ASSET_KIND_TEXTURE, now_ms, &entry) == NULL) {
        return 0;
    }
    length = wire_widget_write(out, WIRE_GAME_PACKET_MAX, &wire);
    return length > 0 && budget_take(entry, 0, now_ms) ? length : 0;
}

/* ---- HTTP ---- */

static void reply_text(HostHttpReply *reply, int status, const char *text)
{
    size_t length = strlen(text);

    reply->status = status;
    reply->content_type = "text/plain";
    reply->body = malloc(length + 1);
    if (reply->body != NULL) {
        memcpy(reply->body, text, length);
        reply->body_length = length;
    }
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* The entry of a session header from the same IP, in the state READY. */
static Entry *session_entry(Host *host, const HostHttpRequest *request, uint64_t now_ms)
{
    uint8_t session[WIRE_SESSION_SIZE];
    int i;

    if (request->session == NULL || strlen(request->session) != SESSION_HEX)
        return NULL;
    for (i = 0; i < WIRE_SESSION_SIZE; i++) {
        int high = hex_digit(request->session[i * 2]), low = hex_digit(request->session[i * 2 + 1]);

        if (high < 0 || low < 0)
            return NULL;
        session[i] = (uint8_t)(high << 4 | low);
    }
    for (i = 0; i < HOST_MAX_ENTRIES; i++) {
        Entry *entry = &host->entries[i];

        if (entry->used && entry->state == HOST_STATE_READY && !too_old(entry, now_ms) &&
            same_ip(&entry->address, &request->from) && memcmp(entry->session, session, WIRE_SESSION_SIZE) == 0)
            return entry;
    }
    return NULL;
}

/* Choose the mods for a client. A mod that the client cannot take is left out, unless it is
 * required: then the whole offer is "incompatible" and "reason" says why. Return the number of
 * mods, or -1. */
static int select_mods(const Host *host, const HostRequest *request, int *chosen, char reason[HOST_REASON_SIZE])
{
    uint64_t total = 0;
    int count = 0, m, f;

    for (m = 0; m < host->catalog.mod_count; m++) {
        const HostMod *mod = &host->catalog.mods[m];
        const char *why = NULL;

        if (mod->bytes > request->limits.mod)
            why = "is above the size limit of the client";
        else if (total + mod->bytes > request->limits.total)
            why = "does not fit in the total size of the client";
        else if (mod->sim && !request->maps)
            why = "needs a client that loads maps";
        for (f = 0; why == NULL && f < mod->file_count; f++) {
            if (mod->files[f].size > request->limits.file)
                why = "has a file above the limit of the client";
            else if (!(request->kinds & host_kind_of_path(mod->files[f].path)))
                why = "has a file type that the client cannot load";
        }
        if (why != NULL) {
            if (mod->required) {
                snprintf(reason, HOST_REASON_SIZE, "The mod %s %s.", mod->id, why);
                return -1;
            }
            continue;
        }
        chosen[count++] = m;
        total += mod->bytes;
    }
    return count;
}

static void http_offer(Host *host, const HostHttpRequest *request, Entry *entry, HostHttpReply *reply)
{
    HostRequest asked;
    int chosen[OFFER_MAX_MODS], count = 0, i;
    OfferStatus status = OFFER_STATUS_NONE;
    char reason[HOST_REASON_SIZE] = "";
    char *text;
    size_t length;

    if (request->body_length > HOST_REQUEST_MAX_BYTES) {
        reply_text(reply, 413, "request too big");
        return;
    }
    if (host_request_parse((const char *)request->body, request->body_length, &asked) != OFFER_ERR_NONE ||
        asked.api < 1) {
        reply_text(reply, 400, "bad request");
        return;
    }
    if (entry->decision == HOST_REFUSE) {
        status = OFFER_STATUS_INCOMPATIBLE;
        snprintf(reason, sizeof reason, "%s", entry->reason[0] != 0 ? entry->reason : "This server refuses this client.");
    } else if (entry->decision == HOST_ACCEPT) {
        count = select_mods(host, &asked, chosen, reason);
        if (count < 0) {
            count = 0;
            status = OFFER_STATUS_INCOMPATIBLE;
        } else if (count > 0) {
            status = OFFER_STATUS_OK;
        }
    }
    {
        HostInfo info;
        HostDetail details[OFFER_MAX_DETAILS];
        const char *players[OFFER_MAX_PLAYERS];
        int k;

        memset(&info, 0, sizeof info);
        info.motd = host->motd;
        info.icon_sha256 = host->icon_sha256;
        info.icon_size = host->icon_size;
        /* Only text that the client reader takes goes into the offer. */
        for (k = 0; k < host->config.detail_count && k < OFFER_MAX_DETAILS && host->config.details != NULL; k++) {
            const HostDetail *d = &host->config.details[k];

            if (d->name != NULL && d->value != NULL && d->name[0] != 0 && strlen(d->name) < OFFER_DETAIL_NAME &&
                strlen(d->value) < OFFER_DETAIL_VALUE && host_text_ok(d->name) && host_text_ok(d->value))
                details[info.detail_count++] = *d;
        }
        info.details = details;
        for (k = 0; k < host->config.player_count && k < OFFER_MAX_PLAYERS && host->config.players != NULL; k++) {
            const char *name = host->config.players[k];

            if (name != NULL && name[0] != 0 && strlen(name) < OFFER_PLAYER_NAME && host_text_ok(name))
                players[info.player_count++] = name;
        }
        info.players = players;
        text = host_offer_write(&host->catalog, chosen, count, status, reason, host->config.plugins,
                                host->config.hide_plugins ? 0 : host->config.plugin_count, &info, &length);
    }
    if (text == NULL) {
        reply_text(reply, 500, "the offer does not fit");
        return;
    }
    entry->offered_mask = 0;
    for (i = 0; i < count; i++)
        entry->offered_mask |= 1u << chosen[i];
    entry->offered_version = host->catalog_version;
    reply->status = 200;
    reply->content_type = "application/json";
    reply->body = (unsigned char *)text;
    reply->body_length = length;
}

static void http_asset(Host *host, const char *hash, const Entry *entry, HostHttpReply *reply)
{
    const HostMod *mod = NULL;
    const HostFile *file;
    int length;

    if (host->icon_size > 0 && strcmp(hash, host->icon_sha256) == 0) {
        /* The image of the server: any client with a session can ask for it. */
        length = snprintf(reply->file_path, sizeof reply->file_path, "%s", host->icon_path);
        reply->file_max = OFFER_ICON_MAX;
        reply->file_size = host->icon_size;
    } else {
        file = host_catalog_find(&host->catalog, hash, &mod);
        if (file == NULL || entry->offered_version != host->catalog_version ||
            !(entry->offered_mask & (1u << (mod - host->catalog.mods)))) {
            reply_text(reply, 404, "not found");
            return;
        }
        length = snprintf(reply->file_path, sizeof reply->file_path, "%s/%s/%s", host->catalog.root, mod->folder,
                          file->path);
        reply->file_max = host->config.limits.file;
        reply->file_size = file->size;
    }
    if (length < 0 || length >= (int)sizeof reply->file_path) {
        reply_text(reply, 404, "not found");
        return;
    }
    memcpy(reply->file_sha256, hash, 64);
    reply->file_sha256[64] = 0;
    reply->pending = 1;
}

void host_http_finish(const Host *host, HostHttpReply *reply)
{
    unsigned char *data;
    char check[65];
    size_t size = 0;

    if (!reply->pending)
        return;
    reply->pending = 0;
    data = host->config.fs->read_file(host->config.fs->context, reply->file_path, reply->file_max, &size);
    if (data == NULL) {
        reply_text(reply, 404, "not found");
        return;
    }
    sha256_buffer(data, size, check);
    if (size != reply->file_size || strcmp(check, reply->file_sha256) != 0) {
        free(data);
        reply_text(reply, 404, "the file changed");
        return;
    }
    reply->status = 200;
    reply->content_type = "application/octet-stream";
    reply->body = data;
    reply->body_length = size;
}

void host_http(Host *host, const HostHttpRequest *request, uint64_t now_ms, HostHttpReply *reply)
{
    host_http_prepare(host, request, now_ms, reply);
    host_http_finish(host, reply);
}

void host_http_prepare(Host *host, const HostHttpRequest *request, uint64_t now_ms, HostHttpReply *reply)
{
    static const char offer_path[] = "/overrosa/v1/offer";
    static const char asset_prefix[] = "/overrosa/v1/asset/";
    Entry *entry;

    memset(reply, 0, sizeof *reply);
    if (request->method == NULL || request->path == NULL) {
        reply_text(reply, 400, "bad request");
        return;
    }
    if (strcmp(request->path, offer_path) == 0) {
        if (strcmp(request->method, "POST") != 0) {
            reply_text(reply, 405, "method not allowed");
            return;
        }
        entry = session_entry(host, request, now_ms);
        if (entry == NULL) {
            reply_text(reply, 403, "forbidden");
            return;
        }
        entry->last_ms = now_ms;
        http_offer(host, request, entry, reply);
        return;
    }
    if (strncmp(request->path, asset_prefix, sizeof asset_prefix - 1) == 0) {
        const char *hash = request->path + sizeof asset_prefix - 1;
        size_t i;

        if (strcmp(request->method, "GET") != 0) {
            reply_text(reply, 405, "method not allowed");
            return;
        }
        entry = session_entry(host, request, now_ms);
        if (entry == NULL) {
            reply_text(reply, 403, "forbidden");
            return;
        }
        if (strlen(hash) != 64) {
            reply_text(reply, 404, "not found");
            return;
        }
        for (i = 0; i < 64; i++)
            if (!((hash[i] >= '0' && hash[i] <= '9') || (hash[i] >= 'a' && hash[i] <= 'f'))) {
                reply_text(reply, 404, "not found");
                return;
            }
        entry->last_ms = now_ms;
        http_asset(host, hash, entry, reply);
        return;
    }
    reply_text(reply, 404, "not found");
}
