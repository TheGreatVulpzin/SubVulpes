/* The files of the folder content/ (slice S3 and S4 of docs/modular.md).
 *
 * A file content/<file>.ini holds one or more sections [<name>]. Each section has the key type=, and the type says
 * which reader gets the section: "item" (item_records.h) or "vehicle" (vehicle_records.h). The filter here cuts a file
 * into one text for each type. It keeps the line numbers: a line that goes away becomes an empty line, so an issue of a
 * reader points at the right line of the original file. It has no dependency on the game.
 */
#ifndef SR_CONTENT_FILE_H
#define SR_CONTENT_FILE_H

#include <stddef.h>

#define CONTENT_FOLDER "content"
#define CONTENT_ISSUE_TEXT_SIZE 96

typedef enum ContentType { CONTENT_TYPE_ITEM, CONTENT_TYPE_VEHICLE, CONTENT_TYPE_COUNT } ContentType;

typedef struct ContentIssue {
    int line;
    char text[CONTENT_ISSUE_TEXT_SIZE];
} ContentIssue;

/* Copy the sections of one type of a file to "out", with a final 0. A section of another type, and the type line of a
 * section, become empty lines. A line before the first section goes to the item text only, where the reader reports it.
 * "out" must have room for length + 1 bytes. "sections" gets the number of sections that went to the text. A section with
 * no type, with a type that is not known or with two type lines goes to no text, and the first one of them fills "issue"
 * (when it is not NULL). Return the length of the text, or -1 when the arguments are wrong. */
int content_filter(const char *text, size_t length, ContentType wanted, char *out, size_t size, int *sections,
                   ContentIssue *issue);

/* Say if a file of content/ is good: no issue of the filter, at least one section, and every reader takes its sections.
 * Return NULL when it is good, or a text of the problem, with the line in "why". */
const char *content_check(const char *text, size_t length, char *why, size_t why_size);

#endif /* SR_CONTENT_FILE_H */
