/* The main function and the main loop of the dedicated server.
 *
 * sr_getpaths sets up the folders, the timers and the settings, then calls
 * sr_dedicatedserverloop. The loop runs one tick every 16 ms. In the hook
 * build, own_main=1 in subvulpes.ini replaces the two game functions with these.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef SR_STANDALONE
#include "hook.h"
#endif
#include "../plugins/server_version.h"
#include "block_mesh.h"
#include "bonds.h"
#include "bullets.h"
#include "events.h"
#include "humans.h"
#include "items.h"
#include "level.h"
#include "logic.h"
#include "objects.h"
#include "options.h"
#include "particles.h"
#include "player.h"
#include "random.h"
#include "system.h"
#include "profiler.h"
#include "server.h"
#include "sr_os.h"
#include "sr_runtime.h"
#include "sr_server.h"
#include "plugin_host.h"
#include "plugin_entities.h"
#include "sv_game_ai.h"
#include "sv_game_mission.h"
#include "sv_game_write.h"
#include "overrosa_glue.h"

#ifndef SR_STANDALONE
#include "loop_calls.h"
#endif

#ifdef SR_STANDALONE
int sv_stop_requested(void);
#endif

/* ------------------------------------------------------------ globals */

#define g_sysinfo sr_data_sysinfo
#define g_debug sr_data_debug
#define g_debugit sr_data_debugit
#define g_dedicated sr_data_dedicated /* 1 once the server is set up */
#define g_numofstaticbonds sr_data_numofstaticbonds

/* The pointers that the game uses to read and write its files. */
#define game_fread_ptr (*((void * *)&sr_data_file_read))
#define game_fwrite_ptr (*((void * *)&sr_data_file_write))
/* The WSADATA record that WSAStartup fills. */
#define wsadata ((void *)(uintptr_t)sr_data_wsadata)

/* ------------------------------------------------------------ main loop */

static int simulating(int state)
{
    return state == 0 || state == 1 || state == 2;
}

/* One server tick (16 ms). */
static void tick(void)
{
    int i, state;

    sv_game_control_poll();
    if (sv_game_control_stopping())
        return;
    if (sv_game_take_reset())
        resetgame();
    sv_control_poll();
    sv_plugins_tick();
    if (sv_plugins_failed())
        return;
    sv_mission_before_tick();

    if (sr_game.state == 2) {
        for (i = 0; i < 256; i++) {
            if (sr_players[i].active != 0 && sr_players[i].is_bot != 0) {
                /* An ended input override gives its parts back as 0. A plugin that controls this bot can replace the default
                 * AI for one tick. */
                sv_input_before_ai(i);
                if (!sv_ai_before_player(i))
                    playerai(i);
                sv_ai_after_player(i);
            }
        }
    }
    servercycle();
    serverrecv();
    overrosa_server_tick();
    /* The overrides of the plugins, then the input locks, over what the clients and the default AI gave. */
    sv_input_apply();
    sv_voice_tick();
    sv_ai_possession_tick();

    nametimer(g_timerlist.physicssim, "physicssim");
    starttimer(g_timerlist.physicssim);
    playersimulation();
    if (simulating(sr_game.state)) {
        g_numofstaticbonds = sr_numofbonds;
        particlesimulation();
        objectsimulation();
        humansimulation();
        itemsimulation();
        bondsimulation2();
        itemlogic();
        itemtimetolive();
        objecttimetolive();
        particletimetolive();
        bondtimetolive();
    }
    logicsimulation();
    stoptimer(g_timerlist.physicssim);

    /* Every 64 ticks the physics time goes to the log text, and to the log file when the
     * debug flag is on. */
    if ((sr_game.ticks & 0x3f) == 0) {
        sprintf(g_debug.log_text, "physics:%d", g_timer[g_timerlist.physicssim].ms);
        if (g_debugit != 0) {
            g_debug.log_file = os_fopen(g_debug.log_path, "rb+");
            if (g_debug.log_file) {
                os_fseek(g_debug.log_file, 0, 2);
                os_fprintf(g_debug.log_file, "%s\r\n", g_debug.log_text);
                os_fclose(g_debug.log_file);
            }
        }
    }
    serversend();
    sr_game.ticks++;
    if (simulating(sr_game.state))
        bulletsimulation();
    /* The state is read before eventsimulation, which can change it. */
    state = sr_game.state;
    eventsimulation();
    if (simulating(state))
        bullettimetolive();
}

/* The slow-server check of the loop. The loop aims at one tick every 16 ms, which is 62.5 ticks per second. */
#define STATUS_INTERVAL_MS 1000
#define NOMINAL_RATE 62.5
#define SLOW_RATE 50.0
#define RECOVER_RATE 58.0
#define SLOW_WARNING_LOST 2.0
#define SLOW_WARNING_GAP_MS 30000

static void count_players(int *players, int *bots)
{
    int p;
    *players = *bots = 0;
    for (p = 0; p < 256; p++) {
        if (sr_players[p].active)
            sr_players[p].is_bot ? ++*bots : ++*players;
    }
}

#define SERVER_INI "user/server.ini"
#define MASTER_DEFAULT_PORT 27590

/* The text after "key=" in the server settings file, trimmed. An empty text when the key or the file is missing. */
static void server_option(const char *want, char *out, size_t size)
{
    char text[1024];
    FILE *file = fopen(SERVER_INI, "rb");
    char *line, *next;
    size_t got, want_length = strlen(want);

    out[0] = 0;
    if (file == NULL)
        return;
    got = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[got] = 0;
    for (line = text; line != NULL && *line != 0; line = next) {
        char *value, *end;

        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        while (*line == ' ' || *line == '\t')
            line++;
        if (_strnicmp(line, want, want_length) != 0)
            continue;
        value = line + want_length;
        while (*value == ' ' || *value == '\t')
            value++;
        if (*value != '=')
            continue;
        value++;
        while (*value == ' ' || *value == '\t')
            value++;
        end = value + strlen(value);
        while (end > value && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        snprintf(out, size, "%s", value);
    }
}

/* master_server in user/server.ini: off (the default), cryptic (ask the Cryptic Sea site), or the address of a server
 * list as "1.2.3.4" or "1.2.3.4:27590". Returns 1 when the server must send its heartbeat. */
static int master_setup(void)
{
    char value[64], address[64];
    unsigned long port = MASTER_DEFAULT_PORT;
    char *colon, *end;
    uint32_t ip;

    server_option("master_server", value, sizeof value);
    if (!value[0] || !_stricmp(value, "off") || !strcmp(value, "0"))
        return 0;
    if (!_stricmp(value, "cryptic")) {
        sv_log("Connecting to the Master Server (www.crypticsea.com)");
        if (!getmasterserverip()) {
            sv_warn("Error connecting to the Master Server (www.crypticsea.com)");
            return 0;
        }
        sv_log("Connected to the Master Server (www.crypticsea.com). Server may be public now.");
        return 1;
    }
    snprintf(address, sizeof address, "%s", value);
    colon = strchr(address, ':');
    if (colon) {
        *colon++ = 0;
        port = strtoul(colon, &end, 10);
        if (*end || port < 1 || port > 65535)
            ip = 0xffffffffu;
        else
            ip = _byteswap_ulong(os_inet_addr(address));
    } else {
        ip = _byteswap_ulong(os_inet_addr(address));
    }
    if (ip == 0xffffffffu || ip == 0) {
        sv_warn("Error connecting to the Master Server (%s)", value);
        return 0;
    }
    sr_masterserver.ip = ip;
    sr_masterserver.port = (int16_t)port;
    sv_log("Sending to the Master Server (%u.%u.%u.%u:%lu). Server may be public now.", (unsigned)(ip >> 24), (unsigned)((ip >> 16) & 0xff),
           (unsigned)((ip >> 8) & 0xff), (unsigned)(ip & 0xff), port);
    return 1;
}

/* Sets the server up from the settings, then runs the ticks. */
void __cdecl sr_dedicatedserverloop(void)
{
    uint32_t next, now, status_ms, game_seed;
    /* The game resets its own tick counter at each round, so the status line counts the ticks that this loop runs. */
    uint32_t ran = 0, status_ran = 0;
    int i, hours, catchup, players = 0, bots = 0;
    uint32_t second_ms, second_ran = 0, slow_warned = 0;
    double lost = 0;
    /* The status line is off by default. The status file has the same numbers. */
    int status_line = getenv("SV_STATUS_LINE") != NULL;
    int master_on;

    /* The Cryptic Sea master server is gone, so the server list is off unless the settings name one. */
    master_on = master_setup();

    if (sr_option.roundtime < 1)
        sr_option.roundtime = 1;
    else if (sr_option.roundtime > 30)
        sr_option.roundtime = 30;
    hours = sr_option.roundtime;
    if (sr_option.maxnumofplayers < 2)
        sr_option.maxnumofplayers = 2;
    else if (sr_option.maxnumofplayers > 128)
        sr_option.maxnumofplayers = 128;
    sr_serverinfo.max_players = sr_option.maxnumofplayers;
    strcpy(sr_serverinfo.name, sr_option.servername);
    sr_game.round_time = hours * 3600;
    sr_game.wait_time = 3600;
    sr_game.end_time = 1260;
    sr_option.net_on = 1;
    sr_option.master_on = master_on;
    disablesocket(0);
    sr_serverinfo.active = 1;
    sr_serverinfo.unused_08 = 1;
    game_seed = (uint32_t)os_time64(NULL);
    init_genrand(game_seed);
    sv_plugins_seed(game_seed);
    sr_loadaccountsserver();
    overrosa_server_prepare_world();
    leveleditor_load();
    setupgame();
    for (i = 0; i < 4; i++)
        sr_market.stocks[i].price = 100.0f;
    sv_entities_clear(SV_ENTITY_PLAYER);
    for (i = 0; i < 256; i++)
        sr_players[i].active = 0;
    sr_game.gametype = sr_option.gametype;
    if (sr_option.gametype != 3 && sr_option.gametype != 4)
        sr_game.gametype = 3;
    resetgame();
    sv_game_ready();
    sv_systems_install();
    g_dedicated = 1;

    /* 16 ms ticks. Behind by 16 ms or more: run up to 5 ticks, then wait again. After the
     * third tick in a row, the schedule restarts from now instead of catching up. */
    next = systemtimer();
    status_ms = next;
    second_ms = next;
    slow_warned = next - SLOW_WARNING_GAP_MS;
    sv_log("Server started on port %u", (unsigned)(uint16_t)sr_bsdsocket.port);
    if (overrosa_enabled())
        overrosa_server_start((uint16_t)sr_bsdsocket.port);
    for (;;) {
#ifdef SR_STANDALONE
        if (sv_stop_requested() || sv_plugins_failed() || sv_game_control_stopping()) {
            sv_log("Server stopping");
            sv_status_state("stopping");
            overrosa_server_stop();
            return;
        }
#endif
        os_sleep(1);
        now = systemtimer();
#ifdef SR_STANDALONE
        /* Once a second: the numbers for the status file, and the check for a slow server. A slow second adds the part of
         * a second that the server lost. A fast stretch clears the sum. The warning needs a sum of two seconds, and it
         * comes at most once every 30 seconds. */
        if (now - second_ms >= STATUS_INTERVAL_MS) {
            double rate = (ran - second_ran) * 1000.0 / (now - second_ms);
            count_players(&players, &bots);
            if (rate < SLOW_RATE)
                lost += (NOMINAL_RATE - rate) / NOMINAL_RATE;
            else if (rate >= RECOVER_RATE)
                lost = 0;
            if (lost >= SLOW_WARNING_LOST && now - slow_warned >= SLOW_WARNING_GAP_MS) {
                sv_warn("The server is %d s behind (%.1f ticks/s)", (int)lost, rate);
                slow_warned = now;
                lost = 0;
            }
            sv_status_update(rate, players, bots, sr_option.maxnumofplayers, (int)(lost * 1000.0),
                             (unsigned)(uint16_t)sr_bsdsocket.port);
            second_ms = now;
            second_ran = ran;
        }
#endif
        /* Every minute: the profile report, and the status line when SV_STATUS_LINE is set. */
        if (now - status_ms >= 60000) {
            uint32_t ms = now - status_ms;
            if (status_line) {
                count_players(&players, &bots);
                sv_log("Server status: %.1f ticks/s, %d player%s, %d bot%s", (ran - status_ran) * 1000.0 / ms, players,
                       players == 1 ? "" : "s", bots, bots == 1 ? "" : "s");
            }
            sv_profile_report();
            status_ms += ms;
            status_ran = ran;
        }
        catchup = 0;
        for (;;) {
            if (now - next < 16 || catchup > 4)
                break;
            catchup++;
            if (catchup < 4)
                next += 16;
            else
                next = systemtimer();
            tick();
            if (sv_game_control_stopping())
                break;
            ++ran;
            now = systemtimer();
        }
    }
}

/* The main function: folders, timers and settings, then the loop. */
void __cdecl sr_getpaths(void)
{
    debug_resetlogfile();
    getcpufrequency();
    setuptimers();
    sr_data_startup_counter = 0; /* a game counter that starts at 0 */
    /* The game reads files through these two pointers (loadblock and others). */
    game_fread_ptr = (void *)os_fread;
    game_fwrite_ptr = (void *)os_fwrite;
    os_getcwd(g_sysinfo.start_dir, 0x200);
    os_getcwd(g_sysinfo.config_dir, 0x200);
    loadsaveoptions(0);
    os_wsastartup(0x101, wsadata);
    sr_dedicatedserverloop();
}

#ifndef SR_STANDALONE
/* ------------------------------------------------------------ hooks */

static uint8_t expect_loop[6] = { 0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf8 };
static uint8_t expect_main[5] = { 0xe8, 0x6b, 0x85, 0xfa, 0xff };
static const uint8_t mask_all[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

static SvHook g_main_hooks[] = {
    { "own_getpaths", 0x5cd10, (void *)(uintptr_t)sr_getpaths, 5, expect_main, mask_all, NULL, 0, 0 },
    { "own_dedicatedserverloop", 0x5c8d0, (void *)(uintptr_t)sr_dedicatedserverloop, 6, expect_loop, mask_all,
      NULL, 0, 0 },
};

/* subvulpes.ini own_main=1: the server runs these two functions instead of the game code. */
int sv_main_loop_install(void)
{
    if (!sv_config_int("own_main", 0))
        return 0;
    return sv_install_hooks(g_main_hooks, 2);
}
#endif /* SR_STANDALONE */
