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

void sv_log(const char *format, ...)
{
    char line[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (sv_test_log_hook)
        sv_test_log_hook(line);
    puts(line);
}

int sv_stop_requested(void)
{
    return 0;
}

void sv_profile_report(void)
{
}
