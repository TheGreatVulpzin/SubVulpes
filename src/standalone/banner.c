/* Start banner of the server console: a fox, the name, the version and one random line. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "server_log.h"

#define ORANGE "\x1b[1m\x1b[38;5;208m"
#define BOLD "\x1b[1m"
#define GRAY "\x1b[90m"
#define RESET "\x1b[0m"

/* The lines that the server has inside. banner_messages.inc has the text. */
static const char *const g_messages[] = {
#include "banner_messages.inc"
};

/* Returns the line for this start, or NULL for no line. The banner has one place that picks the line, so a list
 * from the network can replace the list inside the server later, with the inside list as the fallback. */
static const char *pick_message(void)
{
    size_t count = sizeof g_messages / sizeof g_messages[0];
    if (!count)
        return NULL;
    return g_messages[((size_t)clock() ^ (size_t)time(NULL) * 2654435761u) % count];
}

/* A text writer with a fixed size. A text that does not fit is cut. */
typedef struct {
    char *text;
    size_t size, used;
} Out;

static void put(Out *o, const char *format, ...)
{
    va_list ap;
    int n;
    if (o->used + 1 >= o->size)
        return;
    va_start(ap, format);
    n = vsnprintf(o->text + o->used, o->size - o->used, format, ap);
    va_end(ap);
    if (n < 0)
        return;
    o->used += (size_t)n < o->size - o->used ? (size_t)n : o->size - o->used - 1;
}

/* Writes the line in gray, indented by two spaces. Lines break at spaces to fit the width. */
static void put_wrapped(Out *o, const char *text, int width, int color)
{
    int room = width - 4 > 20 ? width - 4 : 20;
    int col = 1;
    const char *p = text;
    put(o, "  %s\"", color ? GRAY : "");
    while (*p) {
        const char *e = strchr(p, ' '), *q;
        int len = 0;
        if (!e)
            e = p + strlen(p);
        /* Count UTF-8 characters, not bytes. */
        for (q = p; q < e; q++)
            len += ((*q & 0xC0) != 0x80);
        if (col + len > room && col > 1) {
            put(o, "\n   ");
            col = 1;
        }
        put(o, "%.*s", (int)(e - p), p);
        col += len;
        if (*e == ' ') {
            put(o, " ");
            col++;
            e++;
        }
        p = e;
    }
    put(o, "\"%s\n", color ? RESET : "");
}

/* ASCII art from asciiart.eu, ASCII only so the columns line up in any console font.
 * Wide window: running fox by H P Barmario (Morfina), signed "mrf" in the art.
 * Narrow window: small fox by "cp97". */
size_t sv_banner_text(char *out, size_t size, const char *version, int width, int color)
{
    static const char *const wide[] = {
        "   /|_/|",
        "  / ^ ^(_o",
        " /    __.'",
        " /     \\",
        "(_) (_) '._",
        "  '.__     '. .-''-'.",
        "     ( '.   ('.____.''",
        "     _) )'_, )mrf",
        "    (__/ (__/",
    };
    /* "SubVulpes" in the figlet font "small" (39 columns), drawn beside rows 2 to 6 of the fox. */
    static const char *const big[] = {
        " ___      _  __   __    _",
        "/ __|_  _| |_\\ \\ / /  _| |_ __  ___ ___",
        "\\__ \\ || | '_ \\ V / || | | '_ \\/ -_|_-<",
        "|___/\\_,_|_.__/\\_/ \\_,_|_| .__/\\___/__/",
        "                         |_|",
    };
    static const char *const narrow[] = {" ^...^", "<_* *_>", "  \\_/"};
    Out o = {out, size, 0};
    const char *message = pick_message();
    char tail[96];
    int i, rows;
    const char *orange = color ? ORANGE : "", *bold = color ? BOLD : "", *gray = color ? GRAY : "", *reset = color ? RESET : "";
    if (!size)
        return 0;
    out[0] = 0;
    snprintf(tail, sizeof tail, "Sub Rosa server %s", version && version[0] ? version : "development");
    rows = width >= 52 ? 9 : 3;
    put(&o, "\n");
    for (i = 0; i < rows; i++) {
        if (width >= 72) {
            put(&o, "%s%-28s%s", orange, wide[i], reset);
            if (i >= 1 && i <= 5)
                put(&o, "%s%s%s", bold, big[i - 1], reset);
            else if (i == 7)
                put(&o, "%s     %s%s", gray, tail, reset);
        } else if (width >= 52) {
            put(&o, "%s%-28s%s%s%s%s", orange, wide[i], reset, bold, i == 1 ? "SubVulpes" : i == 2 ? tail : "", reset);
        } else {
            put(&o, "%s%-10s%s%s%s%s", orange, narrow[i], reset, bold, i == 1 ? "SubVulpes" : "", reset);
        }
        put(&o, "\n");
    }
    put(&o, "\n");
    if (message) {
        put_wrapped(&o, message, width, color);
        put(&o, "\n");
    }
    return o.used;
}
