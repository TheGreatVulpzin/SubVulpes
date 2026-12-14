/* The records of new item types (slice S3 of docs/modular.md).
 *
 * A mod file items/<file>.ini holds one or more sections [<name>]. Each section is one item type. The code here reads
 * the text and checks every field against a limit. It has no dependency on the game, so the server, the client, the
 * host, the pack tool and a test program all use it and read the same record from the same text.
 *
 * The fields are in two groups (D9). The shared group is what the simulation and the draw code need. The server group
 * is what only the server uses. A client reads the shared group only: the parser zeroes the server group when the
 * "client" flag is set.
 */
#ifndef SR_ITEM_RECORDS_H
#define SR_ITEM_RECORDS_H

#include <stddef.h>

#include "content_limits.h"

#define ITEM_RECORD_NAME_SIZE 64
#define ITEM_RECORD_TITLE_SIZE 32
#define ITEM_RECORD_LIST_SIZE 200
/* The longest file, the most sections of one file, the longest line, the most issues that a parse reports. */
#define ITEM_FILE_MAX_BYTES (256u * 1024u)
#define ITEM_FILE_MAX_SECTIONS 1024
#define ITEM_LINE_MAX 255
#define ITEM_ISSUE_TEXT_SIZE 96
/* The bullet types of the base game. A record points at one of them. */
#define ITEM_RECORD_BULLET_TYPES 4

typedef struct ItemRecord {
    char name[ITEM_RECORD_NAME_SIZE];
    /* Shared group. */
    char title[ITEM_RECORD_TITLE_SIZE]; /* the name that the player reads */
    float mass;
    float size[3];
    float muzzle[3];
    float grip[3];
    int gun;
    int one_handed;
    int fire_delay;
    int bullet_type;
    int ammo;
    float bullet_speed;
    /* A bullet of its own. The four keys come together or not at all: bullet_mass in kg, bullet_drag, bullet_caliber and
     * bullet_length in meters. With them the item has its own bullet type and bullet_type is not read. */
    int own_bullet;
    float bullet_mass;
    float bullet_drag;
    float bullet_caliber;
    float bullet_length;
    float spread;
    int client_param;
    /* The item types that this item goes into (a magazine in a gun): names of base types or of other records of the mod,
     * with commas between them. The game resolves the names. */
    char fits_in[ITEM_RECORD_LIST_SIZE];
    /* The names of the files in the registries. An empty text means that the record has none. */
    char model[ITEM_RECORD_NAME_SIZE];
    char texture[ITEM_RECORD_NAME_SIZE];
    char sound_fire[ITEM_RECORD_NAME_SIZE];
    /* Server group. */
    int price;
    int shop; /* 1: a shop sells the item (the gun stores, or the shop of the label) */
    /* The label of the shops that sell it, from shop=<label> (docs/modular.md, S5b). Empty: the default shop of the kind. */
    char shop_label[CONTENT_SHOP_LABEL_SIZE];
} ItemRecord;

typedef struct ItemIssue {
    int line;
    char section[ITEM_RECORD_NAME_SIZE];
    char text[ITEM_ISSUE_TEXT_SIZE];
} ItemIssue;

typedef struct ItemParse {
    ItemRecord *records; /* room for "max" records */
    int max;
    int count;
    ItemIssue *issues; /* room for "max_issues" issues */
    int max_issues;
    int issue_count;
    /* 1 for a client: the server group stays zero. */
    int client;
} ItemParse;

/* Read the text of one file. Each good section adds a record. A bad section adds an issue and no record, and the other
 * sections stay. A section that comes twice, a name that fails the rules and a file over the limits are issues too.
 * Return the number of records that the call added, or -1 when the text is over the limit of the file. */
int item_records_parse(ItemParse *parse, const char *text, size_t length);

/* Say if a text is a good file: at least one section and no issue. Return NULL when it is good, or the text of the first
 * issue, with the line, in "why". */
const char *item_records_check(const char *text, size_t length, char *why, size_t why_size);

/* The part of a file that a client may get: the sections with the keys of the server group left out. "out" gets a text
 * with a final 0. Return the length, or -1 when it does not fit. */
int item_records_shared_text(const char *text, size_t length, char *out, size_t size);

#endif /* SR_ITEM_RECORDS_H */
