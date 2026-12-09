/* Dedicated server startup. Run in a server folder with data/ and user/. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <timeapi.h>
#include <dbghelp.h>

#include <float.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dbghelp.lib")

#include "sr_runtime.h"
#include "sr_math.h"
#include "plugin_host.h"
#include "server_version.h"
#include "server_log.h"


void __cdecl sr_getpaths(void);
int sv_plugin_inspect_cli(int argc, char **argv);
int sv_plugin_dev_start(const char *folder);
void sv_plugin_dev_stop(void);

/* ------------------------------------------------------------ console and log */

/* The log, the status file and the banner are in server_log.c and server_status.c. */
static HANDLE g_stop_event;

int sv_stop_requested(void)
{
    return g_stop_event && WaitForSingleObject(g_stop_event, 0) == WAIT_OBJECT_0;
}

/* ------------------------------------------------------------ packet capture */

/* SV_PACKETS=<file>: each UDP datagram that the server receives or sends, in the format of
 * instrumentation/hook/capture.c (tools/net/capture.py reads it). The file has player names and chat. */

static FILE *g_packets;
static DWORD g_packets_start, g_packets_flush;

static void capture(uint8_t dir, const void *data, int len, const void *addr)
{
    const uint8_t *sa = (const uint8_t *)addr;
    uint32_t t = GetTickCount() - g_packets_start;
    uint32_t tick = (uint32_t)sr_game.ticks, ip = 0;
    uint16_t port = 0, n = (uint16_t)len;
    if (len <= 0 || len > 0xffff)
        return;
    if (sa && sa[0] == 2 && sa[1] == 0) {  /* sockaddr_in: AF_INET, port (big endian), address */
        port = (uint16_t)(sa[2] << 8 | sa[3]);
        memcpy(&ip, sa + 4, 4);
    }
    fwrite(&dir, 1, 1, g_packets);
    fwrite(&t, 4, 1, g_packets);
    fwrite(&tick, 4, 1, g_packets);
    fwrite(&ip, 4, 1, g_packets);
    fwrite(&port, 2, 1, g_packets);
    fwrite(&n, 2, 1, g_packets);
    fwrite(data, 1, n, g_packets);
    /* Flush each second so a crash loses at most one second of packets. */
    if (t - g_packets_flush >= 1000) {
        fflush(g_packets);
        g_packets_flush = t;
    }
}

/* os_recvfrom and os_sendto (src/platform/os_calls.c) call this for each datagram. */
void sv_capture_packet(int outgoing, const void *data, int len, const void *addr)
{
    if (g_packets)
        capture((uint8_t)outgoing, data, len, addr);
}

static void open_packets(void)
{
    const char *path = getenv("SV_PACKETS");
    uint32_t version = 1, base = 0;
    if (!path)
        return;
    if (!(g_packets = fopen(path, "wb"))) {
        sv_error("Can't open the packet file %s", path);
        return;
    }
    fwrite("SVPK", 4, 1, g_packets);
    fwrite(&version, 4, 1, g_packets);
    fwrite(&base, 4, 1, g_packets);
    g_packets_start = GetTickCount();
    sv_log("Packet capture writes to %s", path);
}

/* SV_TIMERS prints each timer's cycles from the last tick. */
void sv_profile_report(void)
{
    int i;
    if (!getenv("SV_TIMERS"))
        return;
    for (i = 0; i < 256; i++) {
        const Timer *t = &sr_data_timer[i];
        uint64_t last;
        if (!t->name[0])
            continue;
        last = ((uint64_t)(uint32_t)t->total_hi << 32) | (uint32_t)t->total_lo;
        sv_log("[Timer] %s: %.2f Mcycles in the last tick", t->name, last / 1e6);
    }
}

/* ------------------------------------------------------------ sampling profiler */

/* SV_SAMPLE=<file>: a thread reads the EIP of the main thread every millisecond and writes
 * one hex address per line. instrumentation/lift/samples.py maps them to functions with the .map file. */
static HANDLE g_main_thread;
static HANDLE g_sampler;
static volatile LONG g_sampler_stop;
static FILE *g_samples;

static DWORD WINAPI sampler(void *arg)
{
    unsigned count = 0;
    (void)arg;
    timeBeginPeriod(1);
    while (!InterlockedCompareExchange(&g_sampler_stop, 0, 0)) {
        CONTEXT c;
        Sleep(1);
        if (SuspendThread(g_main_thread) == (DWORD)-1)
            continue;
        c.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(g_main_thread, &c))
            fprintf(g_samples, "%08lx\n", c.Eip);
        ResumeThread(g_main_thread);
        if (++count % 1000 == 0)
            fflush(g_samples);
    }
    return 0;
}

static void start_sampler(void)
{
    const char *path = getenv("SV_SAMPLE");
    if (!path || !(g_samples = fopen(path, "w")))
        return;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    fprintf(g_samples, "base %08lx\n", (unsigned long)(uintptr_t)GetModuleHandleA(NULL));
    g_sampler = CreateThread(NULL, 0, sampler, NULL, 0, NULL);
    sv_log("Profiler samples write to %s", path);
}

/* SV_DUMP=<file>: a minidump at a crash. SV_DUMP_TYPE=full adds all game storage.
 * The small dump has the stacks and the memory near them. */
static void write_dump(EXCEPTION_POINTERS *ep)
{
    const char *path = getenv("SV_DUMP"), *type = getenv("SV_DUMP_TYPE");
    int full = type && !strcmp(type, "full");
    MINIDUMP_EXCEPTION_INFORMATION info;
    HANDLE f;
    BOOL ok;
    if (!path)
        return;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        sv_error("Can't write the crash dump %s", path);
        return;
    }
    info.ThreadId = GetCurrentThreadId();
    info.ExceptionPointers = ep;
    info.ClientPointers = FALSE;
    ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f,
                           (MINIDUMP_TYPE)(full ? MiniDumpWithFullMemory | MiniDumpWithHandleData |
                                                      MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules
                                                : MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory |
                                                      MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules),
                           &info, NULL, NULL);
    CloseHandle(f);
    if (ok)
        sv_log("Crash dump saved to %s", path);
    else
        sv_error("Can't write the crash dump %s", path);
}

/* Report the module and offset of a crash for the map file and debugger. */
static LONG WINAPI on_crash(EXCEPTION_POINTERS *ep)
{
    const EXCEPTION_RECORD *er = ep->ExceptionRecord;
    uintptr_t at = (uintptr_t)er->ExceptionAddress;
    HMODULE m = NULL;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (const char *)at, &m))
        GetModuleFileNameA(m, name, sizeof name);
    sv_status_state("crashed");
    sv_error("Crash: exception %08lx at %s+0x%x, data address %08x", er->ExceptionCode,
             strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name, (unsigned)(at - (uintptr_t)m),
             er->NumberParameters >= 2 ? (unsigned)er->ExceptionInformation[1] : 0);
    if (g_packets)
        fflush(g_packets);
    if (g_samples)
        fflush(g_samples);
    write_dump(ep);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* SV_TEST_CRASH=<seconds>: a write to address 0 after that time, to test the crash log and
 * the dump of a launcher preset. */
static DWORD WINAPI test_crash(void *arg)
{
    Sleep((DWORD)(uintptr_t)arg * 1000);
    *(volatile int *)0 = 0;
    return 0;
}

int main(int argc, char **argv)
{
    unsigned cw;
    int cli, argument, native_bypass = 0, restart, exit_code;
    const char *dev_folder = NULL;
    const char *stop_name = getenv("SV_STOP_EVENT");
    sv_log_init();
    for (argument = 1; argument < argc; ++argument) {
        if (!strcmp(argv[argument], "--dev-plugins")) {
            if (dev_folder || argument + 1 >= argc || !argv[argument + 1][0]) {
                fputs("Use --dev-plugins FOLDER once, for a server run or --plugins-check.\n", stderr);
                return 2;
            }
            dev_folder = argv[argument + 1];
            memmove(argv + argument, argv + argument + 2, (size_t)(argc - argument - 1) * sizeof *argv);
            argc -= 2;
            --argument;
        }
    }
    for (argument = 1; argument < argc; ++argument) {
        if (!strcmp(argv[argument], "--allow-unapproved-native")) {
            sv_plugins_native_bypass(1);
            native_bypass = 1;
            memmove(argv + argument, argv + argument + 1, (size_t)(argc - argument) * sizeof *argv);
            --argc;
            --argument;
        }
    }
    if (dev_folder && (native_bypass || (argc != 1 && (argc != 2 || strcmp(argv[1], "--plugins-check"))))) {
        fputs("Use --dev-plugins only for a server run or --plugins-check. Do not combine it with the native bypass.\n", stderr);
        return 2;
    }
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        puts(SV_SERVER_VERSION[0] ? SV_SERVER_VERSION : "development");
        return 0;
    }
    if (argc > 1) {
        if (dev_folder && !sv_plugin_dev_start(dev_folder))
            return 2;
        cli = sv_plugin_inspect_cli(argc, argv);
        if (cli >= 0)
            return cli;
        cli = sv_plugins_cli(argc, argv);
        if (dev_folder)
            sv_plugin_dev_stop();
        if (cli >= 0)
            return cli;
        fprintf(stderr, "Use --plugins-check, --plugins-list, --plugin-enable ID, --plugin-disable ID,\n"
                        "--plugin-hash ID, or --plugin-approve ID SHA256.\n"
                        "--allow-unapproved-native skips content approval only.\n");
        return 2;
    }
    if (stop_name) {
        g_stop_event = OpenEventA(SYNCHRONIZE, FALSE, stop_name);
        if (!g_stop_event) {
            fprintf(stderr, "Cannot set up the stop signal. Launcher is unable to stop the server.\n");
            return 1;
        }
    }
    sv_log_open();
    sv_log_banner(SV_SERVER_VERSION);
    sv_log_stamp(1);
    sv_status_open(SV_SERVER_VERSION);
    sv_log("SubVulpes %s is starting", SV_SERVER_VERSION[0] ? SV_SERVER_VERSION : "development");
    SetUnhandledExceptionFilter(on_crash);
    /* Keep 53-bit x87 precision for game calculations. */
    _controlfp_s(&cw, _PC_53, _MCW_PC);
    x87_init();
    if ((dev_folder && !sv_plugin_dev_start(dev_folder)) || !sv_plugins_start()) {
        sv_plugins_stop();
        if (dev_folder)
            sv_plugin_dev_stop();
        sv_status_state("stopped");
        sv_log_close();
        if (g_stop_event)
            CloseHandle(g_stop_event);
        return 2;
    }
    sv_control_start();
    open_packets();
    start_sampler();
    if (getenv("SV_TEST_CRASH"))
        CreateThread(NULL, 0, test_crash, (void *)(uintptr_t)atoi(getenv("SV_TEST_CRASH")), 0, NULL);
    sr_getpaths();
    restart = sv_game_control_restarting();
    sv_control_stop();
    sv_plugins_stop();
    if (dev_folder)
        sv_plugin_dev_stop();
    InterlockedExchange(&g_sampler_stop, 1);
    if (g_sampler) {
        WaitForSingleObject(g_sampler, INFINITE);
        CloseHandle(g_sampler);
    }
    if (g_main_thread)
        CloseHandle(g_main_thread);
    /* Exit code 75 asks the launcher or a service wrapper to start the server again. */
    exit_code = sv_plugins_failed() ? 2 : restart ? 75 : 0;
    sv_log("Server stopped (Exit Code: %d)", exit_code);
    sv_status_state("stopped");
    if (g_samples)
        fclose(g_samples);
    if (g_packets)
        fclose(g_packets);
    sv_log_close();
    if (g_stop_event)
        CloseHandle(g_stop_event);
    return exit_code;
}
