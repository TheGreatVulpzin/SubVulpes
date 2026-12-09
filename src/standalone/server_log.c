/* Log of the server: levels, line format, the log file, its rotation and the start banner. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sr_runtime.h"
#include "server_log.h"

#ifdef SV_HAVE_MINIZ
#include "miniz.h"
#endif

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

/* The server keeps this many old logs. The oldest ones are deleted. */
#define KEEP_LOGS 1000
#define LOG_PATH_MAX 520

static FILE *g_file;
static int g_stamp;
static int g_line_open;
static CRITICAL_SECTION g_lock;
static HANDLE g_packer;
static char g_dir[LOG_PATH_MAX], g_stem[128];

void sv_log_init(void)
{
    InitializeCriticalSection(&g_lock);
}

void sv_log_stamp(int on)
{
    g_stamp = on;
}

/* ------------------------------------------------------------ lines */

static void write_both(const char *s)
{
    fputs(s, stdout);
    fflush(stdout);
    if (g_file) {
        fputs(s, g_file);
        fflush(g_file);
    }
}

/* Writes the text. In a server run, each new line starts with the local time and the level, as
 * "[12:34:56] [INFO]: text". A line with a tab is a data line for a program: it stays plain. */
static void emit(const char *level, const char *text)
{
    EnterCriticalSection(&g_lock);
    while (*text) {
        const char *end = strchr(text, '\n');
        size_t part = end ? (size_t)(end - text) + 1 : strlen(text), done = 0;
        char stamp[48], piece[1024];
        if (g_stamp && !g_line_open && !memchr(text, '\t', part)) {
            SYSTEMTIME t;
            GetLocalTime(&t);
            snprintf(stamp, sizeof stamp, "[%02d:%02d:%02d] [%s]: ", t.wHour, t.wMinute, t.wSecond, level);
            write_both(stamp);
        }
        /* A long line goes out in parts. */
        while (done < part) {
            size_t n = part - done < sizeof piece - 1 ? part - done : sizeof piece - 1;
            memcpy(piece, text + done, n);
            piece[n] = 0;
            write_both(piece);
            done += n;
        }
        g_line_open = end == NULL;
        text += part;
    }
    LeaveCriticalSection(&g_lock);
}

static void emit_format(const char *level, const char *fmt, va_list ap)
{
    char line[1024];
    vsnprintf(line, sizeof line - 1, fmt, ap);
    line[sizeof line - 2] = 0;
    strcat(line, "\n");
    emit(level, line);
}

void sv_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit_format("INFO", fmt, ap);
    va_end(ap);
}

void sv_warn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit_format("WARN", fmt, ap);
    va_end(ap);
}

void sv_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit_format("ERROR", fmt, ap);
    va_end(ap);
}

/* The printf of the game. It replaces the printf of MSVCR100, which writes to its own stdout and cannot copy the text to the log. */
int __cdecl sv_printf(const char *fmt, ...)
{
    char text[1024];
    int n;
    va_list ap;
    va_start(ap, fmt);
    n = vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    emit("INFO", text);
    return n;
}

/* ------------------------------------------------------------ banner */

static int console_width(HANDLE out)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(out, &info))
        return info.srWindow.Right - info.srWindow.Left + 1;
    return 80;
}

/* A console gets the banner with colors, and the file gets it as plain text. Other readers (the launcher) get the plain text from the file. */
void sv_log_banner(const char *version)
{
    static char text[4096];
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    int console = out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &mode);
    EnterCriticalSection(&g_lock);
    if (console && SetConsoleOutputCP(CP_UTF8) && SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        sv_banner_text(text, sizeof text, version, console_width(out), 1);
        fputs(text, stdout);
        fflush(stdout);
        sv_banner_text(text, sizeof text, version, 80, 0);
        if (g_file) {
            fputs(text, g_file);
            fflush(g_file);
        }
    } else {
        sv_banner_text(text, sizeof text, version, 80, 0);
        write_both(text);
    }
    LeaveCriticalSection(&g_lock);
}

/* ------------------------------------------------------------ rotation */

static void split_path(const char *path)
{
    const char *slash = strrchr(path, '\\'), *slash2 = strrchr(path, '/'), *name, *dot;
    size_t dir_length, stem_length;
    if (slash2 > slash)
        slash = slash2;
    name = slash ? slash + 1 : path;
    dir_length = (size_t)(name - path);
    if (dir_length >= sizeof g_dir)
        dir_length = sizeof g_dir - 1;
    memcpy(g_dir, path, dir_length);
    g_dir[dir_length] = 0;
    dot = strrchr(name, '.');
    stem_length = dot && dot > name ? (size_t)(dot - name) : strlen(name);
    if (stem_length >= sizeof g_stem)
        stem_length = sizeof g_stem - 1;
    memcpy(g_stem, name, stem_length);
    g_stem[stem_length] = 0;
}

static int exists(const char *path)
{
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

/* The old log gets the date of its last write: logs/latest-2026-12-09-1.log. The number is for several starts on one day. */
static void rotate(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA info;
    FILETIME local;
    SYSTEMTIME t;
    int n;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info) || (!info.nFileSizeLow && !info.nFileSizeHigh))
        return;
    FileTimeToLocalFileTime(&info.ftLastWriteTime, &local);
    FileTimeToSystemTime(&local, &t);
    for (n = 1; n < 10000; ++n) {
        char target[LOG_PATH_MAX + 160], packed[LOG_PATH_MAX + 164];
        snprintf(target, sizeof target, "%s%s-%04d-%02d-%02d-%d.log", g_dir, g_stem, t.wYear, t.wMonth, t.wDay, n);
        snprintf(packed, sizeof packed, "%s.gz", target);
        if (exists(target) || exists(packed))
            continue;
        MoveFileExA(path, target, 0);
        return;
    }
}

#ifdef SV_HAVE_MINIZ
/* Writes src as a gzip file at dst: header, raw deflate data, CRC-32 and size. The source file is deleted when all is written. */
static int gzip_file(const char *src, const char *dst)
{
    FILE *in = fopen(src, "rb"), *out;
    long size;
    unsigned char *data = NULL, *packed = NULL, head[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 255}, tail[8];
    size_t packed_size = 0;
    uint32_t crc;
    char tmp[LOG_PATH_MAX + 170];
    int ok = 0;
    if (!in)
        return 0;
    fseek(in, 0, SEEK_END);
    size = ftell(in);
    fseek(in, 0, SEEK_SET);
    /* A log above 256 MiB stays as it is. */
    if (size < 0 || size > 256L * 1024 * 1024) {
        fclose(in);
        return 0;
    }
    data = (unsigned char *)malloc(size ? (size_t)size : 1);
    if (data && fread(data, 1, (size_t)size, in) == (size_t)size)
        packed = (unsigned char *)tdefl_compress_mem_to_heap(data, (size_t)size, &packed_size,
                                                             (int)tdefl_create_comp_flags_from_zip_params(MZ_DEFAULT_LEVEL, -MZ_DEFAULT_WINDOW_BITS, MZ_DEFAULT_STRATEGY));
    fclose(in);
    if (packed) {
        crc = (uint32_t)mz_crc32(MZ_CRC32_INIT, data, (size_t)size);
        tail[0] = (unsigned char)crc; tail[1] = (unsigned char)(crc >> 8); tail[2] = (unsigned char)(crc >> 16); tail[3] = (unsigned char)(crc >> 24);
        tail[4] = (unsigned char)size; tail[5] = (unsigned char)(size >> 8); tail[6] = (unsigned char)(size >> 16); tail[7] = (unsigned char)(size >> 24);
        snprintf(tmp, sizeof tmp, "%s.tmp", dst);
        out = fopen(tmp, "wb");
        if (out) {
            ok = fwrite(head, 1, sizeof head, out) == sizeof head && fwrite(packed, 1, packed_size, out) == packed_size &&
                 fwrite(tail, 1, sizeof tail, out) == sizeof tail;
            ok = fclose(out) == 0 && ok;
            if (ok)
                ok = MoveFileExA(tmp, dst, MOVEFILE_REPLACE_EXISTING) != 0;
            if (!ok)
                DeleteFileA(tmp);
        }
        mz_free(packed);
    }
    free(data);
    if (ok)
        DeleteFileA(src);
    return ok;
}
#endif

typedef struct {
    char path[LOG_PATH_MAX + 160];
    FILETIME written;
} OldLog;

static int older(const void *a, const void *b)
{
    return CompareFileTime(&((const OldLog *)a)->written, &((const OldLog *)b)->written);
}

/* Packs each old log and deletes the oldest ones above KEEP_LOGS. It runs on its own thread, so the start of the server does not wait. */
static DWORD WINAPI packer(LPVOID unused)
{
    static OldLog list[KEEP_LOGS + 4096];
    char pattern[LOG_PATH_MAX + 160];
    WIN32_FIND_DATAA f;
    HANDLE h;
    size_t count = 0, i;
    int pass;
    (void)unused;
#ifdef SV_HAVE_MINIZ
    snprintf(pattern, sizeof pattern, "%s%s-*.log", g_dir, g_stem);
    h = FindFirstFileA(pattern, &f);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char src[LOG_PATH_MAX + 160], dst[LOG_PATH_MAX + 164];
            size_t length = strlen(f.cFileName);
            /* A match of "*.log" can also be "x.log.gz" on some systems: only a name that ends with ".log" counts. */
            if (length < 4 || strcmp(f.cFileName + length - 4, ".log") || (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                continue;
            snprintf(src, sizeof src, "%s%s", g_dir, f.cFileName);
            snprintf(dst, sizeof dst, "%s.gz", src);
            gzip_file(src, dst);
        } while (FindNextFileA(h, &f));
        FindClose(h);
    }
#endif
    for (pass = 0; pass < 2; ++pass) {
        snprintf(pattern, sizeof pattern, "%s%s-*.log%s", g_dir, g_stem, pass ? ".gz" : "");
        h = FindFirstFileA(pattern, &f);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do {
            size_t length = strlen(f.cFileName);
            if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || count >= sizeof list / sizeof list[0])
                continue;
            if (!pass && (length < 4 || strcmp(f.cFileName + length - 4, ".log")))
                continue;
            snprintf(list[count].path, sizeof list[count].path, "%s%s", g_dir, f.cFileName);
            list[count].written = f.ftLastWriteTime;
            ++count;
        } while (FindNextFileA(h, &f));
        FindClose(h);
    }
    if (count > KEEP_LOGS) {
        qsort(list, count, sizeof list[0], older);
        for (i = 0; i < count - KEEP_LOGS; ++i)
            DeleteFileA(list[i].path);
    }
    return 0;
}

/* ------------------------------------------------------------ log file */

void sv_log_open(void)
{
    const char *path = getenv("SV_LOG");
    if (!path || !path[0]) {
        CreateDirectoryA("logs", NULL);
        path = "logs\\latest.log";
    }
    split_path(path);
    rotate(path);
    if (!(g_file = fopen(path, "w")))
        sv_error("Can't open the log file %s", path);
    g_packer = CreateThread(NULL, 0, packer, NULL, 0, NULL);
}

void sv_log_close(void)
{
    if (g_packer) {
        WaitForSingleObject(g_packer, 10000);
        CloseHandle(g_packer);
        g_packer = NULL;
    }
    EnterCriticalSection(&g_lock);
    if (g_file) {
        fclose(g_file);
        g_file = NULL;
    }
    LeaveCriticalSection(&g_lock);
}
