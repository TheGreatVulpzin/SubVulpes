/* Status file of the server. The launcher reads it instead of the text of the log. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server_log.h"

/* The file is JSON with one flat object. The server writes a temporary file and renames it, so a reader never sees half a file.
 * "updated" is the time of the last write in milliseconds since 1970. A reader that finds it old knows that the server is stuck. */
static char g_path[520];
static char g_version[64];
static char g_state[16] = "starting";
static CRITICAL_SECTION g_lock;
static int g_open;
static DWORD g_started;
static double g_tps;
static int g_players, g_bots, g_max_players, g_behind_ms;
static unsigned g_port;

static unsigned long long now_ms(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (u.QuadPart - 116444736000000000ULL) / 10000ULL;
}

static void write_file(void)
{
    char text[768], tmp[sizeof g_path + 8];
    FILE *f;
    if (!g_open)
        return;
    snprintf(text, sizeof text,
             "{\"state\":\"%s\",\"version\":\"%s\",\"pid\":%lu,\"port\":%u,\"ticks_per_second\":%.1f,\"players\":%d,\"bots\":%d,"
             "\"max_players\":%d,\"behind_ms\":%d,\"uptime_s\":%lu,\"updated\":%llu}\n",
             g_state, g_version, (unsigned long)GetCurrentProcessId(), g_port, g_tps, g_players, g_bots, g_max_players, g_behind_ms,
             (unsigned long)((GetTickCount() - g_started) / 1000), now_ms());
    snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
    f = fopen(tmp, "wb");
    if (!f)
        return;
    fputs(text, f);
    if (fclose(f) != 0 || !MoveFileExA(tmp, g_path, MOVEFILE_REPLACE_EXISTING))
        DeleteFileA(tmp);
}

void sv_status_open(const char *version)
{
    const char *path = getenv("SV_STATUS");
    size_t i;
    if (!path || !path[0] || strlen(path) >= sizeof g_path)
        return;
    InitializeCriticalSection(&g_lock);
    strcpy(g_path, path);
    snprintf(g_version, sizeof g_version, "%s", version && version[0] ? version : "development");
    /* The version goes into JSON text: a character that needs an escape becomes a dash. */
    for (i = 0; g_version[i]; ++i)
        if (g_version[i] == '"' || g_version[i] == '\\' || (unsigned char)g_version[i] < 32)
            g_version[i] = '-';
    g_started = GetTickCount();
    g_open = 1;
    EnterCriticalSection(&g_lock);
    write_file();
    LeaveCriticalSection(&g_lock);
}

void sv_status_state(const char *state)
{
    if (!g_open)
        return;
    EnterCriticalSection(&g_lock);
    snprintf(g_state, sizeof g_state, "%s", state);
    write_file();
    LeaveCriticalSection(&g_lock);
}

void sv_status_update(double ticks_per_second, int players, int bots, int max_players, int behind_ms, unsigned port)
{
    if (!g_open)
        return;
    EnterCriticalSection(&g_lock);
    g_tps = ticks_per_second;
    g_players = players;
    g_bots = bots;
    g_max_players = max_players;
    g_behind_ms = behind_ms;
    g_port = port;
    snprintf(g_state, sizeof g_state, "running");
    write_file();
    LeaveCriticalSection(&g_lock);
}
