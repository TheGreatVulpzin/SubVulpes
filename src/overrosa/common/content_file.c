/* The filter of the files of content/. See content_file.h. */
#include "content_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "item_records.h"
#include "vehicle_records.h"

#define LINE_MAX_SCAN 255

static const char *const type_names[CONTENT_TYPE_COUNT] = {"item", "vehicle"};

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int equal_no_case(const char *a, const char *b)
{
    for (; *a != 0 && lower((unsigned char)*a) == lower((unsigned char)*b); a++, b++)
        ;
    return lower((unsigned char)*a) == lower((unsigned char)*b);
}

/* The line at "start" with "n" bytes, with no space at both ends. Return the start and set the length. */
static const char *trimmed(const char *start, size_t n, size_t *out_length)
{
    while (n > 0 && (*start == ' ' || *start == '\t')) {
        start++;
        n--;
    }
    while (n > 0 && (start[n - 1] == ' ' || start[n - 1] == '\t' || start[n - 1] == '\r'))
        n--;
    *out_length = n;
    return start;
}

/* Say if a line is the key "type". Copy the value to "value" (a text with a final 0) and return 1. */
static int type_line(const char *line, size_t n, char *value, size_t value_size)
{
    const char *key, *eq;
    size_t key_length, value_length;

    if (n > LINE_MAX_SCAN)
        return 0;
    line = trimmed(line, n, &n);
    eq = memchr(line, '=', n);
    if (eq == NULL || line[0] == '[' || line[0] == ';' || line[0] == '#')
        return 0;
    key = trimmed(line, (size_t)(eq - line), &key_length);
    if (key_length != 4) {
        return 0;
    } else {
        char copy[8];

        memcpy(copy, key, 4);
        copy[4] = 0;
        if (!equal_no_case(copy, "type"))
            return 0;
    }
    line = trimmed(eq + 1, n - (size_t)(eq + 1 - line), &value_length);
    if (value_length >= value_size)
        value_length = value_size - 1;
    memcpy(value, line, value_length);
    value[value_length] = 0;
    return 1;
}

static int is_header(const char *line, size_t n)
{
    line = trimmed(line, n, &n);
    return n > 0 && line[0] == '[';
}

/* The type of the section that starts at "pos" (a header) and ends at the next header, or -1 for a type that is wrong. Fill
 * "text" with the reason. */
static int section_type(const char *text, size_t length, size_t pos, char *reason, size_t reason_size, int *reason_line,
                        int header_line)
{
    int type = -1, count = 0, line = header_line, t;
    size_t at = pos;

    /* The first line is the header. */
    while (at < length && text[at] != '\n')
        at++;
    if (at < length)
        at++;
    line++;
    while (at < length) {
        size_t start = at;
        char value[CONTENT_ISSUE_TEXT_SIZE];

        while (at < length && text[at] != '\n')
            at++;
        if (is_header(text + start, at - start))
            break;
        if (type_line(text + start, at - start, value, sizeof value)) {
            count++;
            if (count > 1) {
                snprintf(reason, reason_size, "the key type comes twice");
                *reason_line = line;
                return -1;
            }
            for (t = 0; t < CONTENT_TYPE_COUNT; t++)
                if (equal_no_case(value, type_names[t]))
                    type = t;
            if (type < 0) {
                snprintf(reason, reason_size, "the type is not known");
                *reason_line = line;
                return -1;
            }
        }
        if (at < length)
            at++;
        line++;
    }
    if (type < 0) {
        snprintf(reason, reason_size, "the key type is missing");
        *reason_line = header_line;
    }
    return type;
}

int content_filter(const char *text, size_t length, ContentType wanted, char *out, size_t size, int *sections,
                   ContentIssue *issue)
{
    size_t pos = 0, used = 0;
    int line = 0, keep = wanted == CONTENT_TYPE_ITEM, count = 0, reported = 0;

    if (text == NULL || out == NULL || size < length + 1 || (int)wanted < 0 || wanted >= CONTENT_TYPE_COUNT)
        return -1;
    if (issue != NULL)
        memset(issue, 0, sizeof *issue);
    while (pos < length) {
        size_t start = pos, n;
        int is_type_line = 0;
        char value[CONTENT_ISSUE_TEXT_SIZE];

        while (pos < length && text[pos] != '\n')
            pos++;
        n = pos - start;
        if (pos < length)
            pos++;
        line++;
        if (is_header(text + start, n)) {
            char reason[CONTENT_ISSUE_TEXT_SIZE];
            int reason_line = 0, type = section_type(text, length, start, reason, sizeof reason, &reason_line, line);

            if (type < 0) {
                keep = 0;
                if (issue != NULL && !reported) {
                    issue->line = reason_line;
                    snprintf(issue->text, sizeof issue->text, "%s", reason);
                    reported = 1;
                }
            } else {
                keep = type == (int)wanted;
                if (keep)
                    count++;
            }
        } else if (type_line(text + start, n, value, sizeof value)) {
            is_type_line = 1;
        }
        if (keep && !is_type_line) {
            memcpy(out + used, text + start, pos - start);
            used += pos - start;
        } else if (pos > start && text[pos - 1] == '\n') {
            out[used++] = '\n';
        }
    }
    out[used] = 0;
    if (sections != NULL)
        *sections = count;
    return (int)used;
}

const char *content_check(const char *text, size_t length, char *why, size_t why_size)
{
    char *part;
    ContentIssue issue;
    int total = 0, t;
    const char *problem = NULL;

    if (length > ITEM_FILE_MAX_BYTES)
        return "the file is too long";
    part = (char *)malloc(length + 1);
    if (part == NULL)
        return "no memory";
    for (t = 0; t < CONTENT_TYPE_COUNT && problem == NULL; t++) {
        int sections = 0, n = content_filter(text, length, (ContentType)t, part, length + 1, &sections, t == 0 ? &issue : NULL);

        if (n < 0) {
            problem = "the file cannot be read";
        } else if (t == 0 && issue.text[0] != 0) {
            if (why != NULL && why_size > 0)
                snprintf(why, why_size, "line %d: %s", issue.line, issue.text);
            problem = "a section is wrong";
        } else if (sections > 0) {
            total += sections;
            problem = t == CONTENT_TYPE_ITEM ? item_records_check(part, (size_t)n, why, why_size)
                                             : vehicle_records_check(part, (size_t)n, why, why_size);
        }
    }
    free(part);
    if (problem == NULL && total == 0)
        return "the file has no section";
    return problem;
}
