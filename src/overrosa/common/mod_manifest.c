/* The manifest of a mod (mod.ini): lines of key=value. */
#include "mod_manifest.h"

#include <stdlib.h>
#include <string.h>

/* Cut the spaces at both ends of a text in place. Return the start. */
static char *trim(char *text)
{
    char *end;

    while (*text == ' ' || *text == '\t')
        text++;
    end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        end--;
    *end = 0;
    return text;
}

/* Copy a value into a field. Return 0 when it does not fit. */
static int copy(char *field, size_t size, const char *value)
{
    if (strlen(value) >= size)
        return 0;
    strcpy(field, value);
    return 1;
}

int mod_manifest_parse(char *text, ModManifest *out)
{
    char *line, *next;

    memset(out, 0, sizeof *out);
    for (line = text; line != NULL; line = next) {
        char *equals, *key, *value;

        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        key = trim(line);
        if (*key == 0 || *key == '#' || *key == ';')
            continue;
        equals = strchr(key, '=');
        if (equals == NULL)
            continue;
        *equals = 0;
        value = trim(equals + 1);
        key = trim(key);
        if (strcmp(key, "id") == 0) {
            if (!copy(out->id, sizeof out->id, value))
                return 0;
        } else if (strcmp(key, "name") == 0) {
            if (!copy(out->name, sizeof out->name, value))
                return 0;
        } else if (strcmp(key, "version") == 0) {
            if (!copy(out->version, sizeof out->version, value))
                return 0;
        } else if (strcmp(key, "min_api") == 0) {
            char *end;
            long number = strtol(value, &end, 10);

            out->min_api = (*value != 0 && *end == 0 && number >= 1 && number <= 1000) ? (int)number : 0;
        } else if (strcmp(key, "required") == 0) {
            out->has_required = 1;
            out->required = strcmp(value, "1") == 0 || strcmp(value, "true") == 0;
        }
    }
    return 1;
}
