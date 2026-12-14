#include "host_head.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define head_stricmp _stricmp
#else
#include <strings.h>
#define head_stricmp strcasecmp
#endif

/* Say if a comma list (the value of Connection) holds a token, with no case. */
static int value_has_token(const char *value, const char *token)
{
    size_t length = strlen(token);

    while (*value != 0) {
        size_t n;

        while (*value == ' ' || *value == '\t' || *value == ',')
            value++;
        for (n = 0; value[n] != 0 && value[n] != ',' && value[n] != ' ' && value[n] != '\t'; n++)
            ;
        if (n == length) {
            size_t i;

            for (i = 0; i < n; i++)
                if (value[i] != token[i] && value[i] != token[i] - 32)
                    break;
            if (i == n)
                return 1;
        }
        value += n;
    }
    return 0;
}

int host_head_parse(char *text, size_t length, size_t max_body, HostHead *out)
{
    char *end = strstr(text, "\r\n\r\n"), *line, *next, *space;
    size_t have_body;
    int seen_length = 0;

    if (end == NULL)
        return HOST_HEAD_MORE;
    *end = 0;
    out->head_size = (size_t)(end + 4 - text);
    if (out->head_size > length)
        return 400;
    have_body = length - out->head_size;
    memset(out, 0, offsetof(HostHead, head_size));

    line = text;
    next = strstr(line, "\r\n");
    if (next != NULL)
        *next = 0;
    space = strchr(line, ' ');
    if (space == NULL || space - line >= (int)sizeof out->method)
        return 400;
    memcpy(out->method, line, (size_t)(space - line));
    line = space + 1;
    space = strchr(line, ' ');
    if (space == NULL || space - line >= (int)sizeof out->path || space == line)
        return 400;
    memcpy(out->path, line, (size_t)(space - line));
    out->path[space - line] = 0;
    if (strcmp(space + 1, "HTTP/1.1") != 0 && strcmp(space + 1, "HTTP/1.0") != 0)
        return 400;
    out->close = strcmp(space + 1, "HTTP/1.0") == 0;

    for (line = next != NULL ? next + 2 : NULL; line != NULL && *line != 0; line = next != NULL ? next + 2 : NULL) {
        char *colon;

        next = strstr(line, "\r\n");
        if (next != NULL)
            *next = 0;
        colon = strchr(line, ':');
        if (colon == NULL)
            return 400;
        *colon++ = 0;
        while (*colon == ' ' || *colon == '\t')
            colon++;
        if (head_stricmp(line, "X-OverRosa-Session") == 0) {
            if (strlen(colon) >= sizeof out->session)
                return 400;
            strcpy(out->session, colon);
        } else if (head_stricmp(line, "Content-Length") == 0) {
            char *stop;
            unsigned long value;

            if (seen_length || *colon < '0' || *colon > '9')
                return 400;
            value = strtoul(colon, &stop, 10);
            if (*stop != 0)
                return 400;
            if (value > max_body)
                return 413;
            out->content_length = value;
            seen_length = 1;
        } else if (head_stricmp(line, "Connection") == 0) {
            if (value_has_token(colon, "close"))
                out->close = 1;
        } else if (head_stricmp(line, "Transfer-Encoding") == 0 || head_stricmp(line, "Expect") == 0) {
            return 400;
        }
    }
    if (have_body > out->content_length)
        return 400;
    return 0;
}
