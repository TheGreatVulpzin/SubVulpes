/* Native platform services for focused tests of the real game sources. */
#include <stdarg.h>
#include <stdio.h>

/* The calls of src/platform/os_calls.c to the server program. A test has no packet capture. */
int __cdecl sv_printf(const char *format, ...)
{
    int count;
    va_list args;
    va_start(args, format);
    count = vprintf(format, args);
    va_end(args);
    return count;
}

void sv_capture_packet(int outgoing, const void *data, int len, const void *addr)
{
    (void)outgoing;
    (void)data;
    (void)len;
    (void)addr;
}

/* A test program can set this hook to read each log line. The plugin test runner uses it. */
void (*sv_test_log_hook)(const char *line);

/* The tests read the plain text of a line, so the three levels write the same. */
static void test_log_line(const char *format, va_list args)
{
    char line[1024];
    vsnprintf(line, sizeof line, format, args);
    if (sv_test_log_hook)
        sv_test_log_hook(line);
    puts(line);
}

void sv_log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    test_log_line(format, args);
    va_end(args);
}

void sv_warn(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    test_log_line(format, args);
    va_end(args);
}

void sv_error(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    test_log_line(format, args);
    va_end(args);
}

/* The tests have no status file. */
void sv_status_state(const char *state)
{
    (void)state;
}

void sv_status_update(double ticks_per_second, int players, int bots, int max_players, int behind_ms, unsigned port)
{
    (void)ticks_per_second;
    (void)players;
    (void)bots;
    (void)max_players;
    (void)behind_ms;
    (void)port;
}

int sv_stop_requested(void)
{
    return 0;
}

void sv_profile_report(void)
{
}
