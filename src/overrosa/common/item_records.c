/* The reader of the item records. See item_records.h and docs/modular.md (S3). */
#include "item_records.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"

typedef enum KeyType { KEY_FLOAT, KEY_INT, KEY_BOOL, KEY_VEC3, KEY_NAME, KEY_TITLE, KEY_LIST, KEY_SHOP } KeyType;

typedef struct Key {
    const char *name;
    KeyType type;
    size_t offset;
    double min, max;
    int server; /* 1 for the server group */
    int required;
} Key;

#define FIELD(f) offsetof(ItemRecord, f)

/* The limits are wide enough for a real item and small enough that a wrong number cannot break the physics. */
static const Key keys[] = {
    {"title", KEY_TITLE, FIELD(title), 0, 0, 0, 0},
    {"mass", KEY_FLOAT, FIELD(mass), 0.001, 1000.0, 0, 1},
    {"size", KEY_VEC3, FIELD(size), 0.001, 32.0, 0, 1},
    {"muzzle", KEY_VEC3, FIELD(muzzle), -32.0, 32.0, 0, 0},
    {"grip", KEY_VEC3, FIELD(grip), -32.0, 32.0, 0, 0},
    {"gun", KEY_BOOL, FIELD(gun), 0, 1, 0, 0},
    {"one_handed", KEY_BOOL, FIELD(one_handed), 0, 1, 0, 0},
    {"fire_delay", KEY_INT, FIELD(fire_delay), 0, 600, 0, 0},
    {"bullet_type", KEY_INT, FIELD(bullet_type), 0, ITEM_RECORD_BULLET_TYPES - 1, 0, 0},
    {"bullet_mass", KEY_FLOAT, FIELD(bullet_mass), 0.0005, 0.1, 0, 0},
    {"bullet_drag", KEY_FLOAT, FIELD(bullet_drag), 0.0, 0.1, 0, 0},
    {"bullet_caliber", KEY_FLOAT, FIELD(bullet_caliber), 0.001, 0.05, 0, 0},
    {"bullet_length", KEY_FLOAT, FIELD(bullet_length), 0.005, 0.2, 0, 0},
    {"ammo", KEY_INT, FIELD(ammo), 0, 1000, 0, 0},
    {"bullet_speed", KEY_FLOAT, FIELD(bullet_speed), 0.0, 100.0, 0, 0},
    {"spread", KEY_FLOAT, FIELD(spread), 0.0, 1.0, 0, 0},
    {"client_param", KEY_INT, FIELD(client_param), 0, 1000, 0, 0},
    {"fits_in", KEY_LIST, FIELD(fits_in), 0, 0, 0, 0},
    {"model", KEY_NAME, FIELD(model), 0, 0, 0, 0},
    {"texture", KEY_NAME, FIELD(texture), 0, 0, 0, 0},
    {"sound_fire", KEY_NAME, FIELD(sound_fire), 0, 0, 0, 0},
    {"price", KEY_INT, FIELD(price), 0, 1000000, 1, 0},
    {"shop", KEY_SHOP, FIELD(shop), 0, 1, 1, 0},
};

enum { KEY_COUNT = (int)(sizeof keys / sizeof keys[0]) };

typedef struct Reader {
    ItemParse *parse;
    ItemRecord cur;
    char section[ITEM_RECORD_NAME_SIZE];
    int open;          /* a section is being read */
    int bad;           /* the section has an issue already */
    int line;          /* the line of the header */
    int key_line;      /* the line of the key that is read */
    unsigned long seen; /* the keys of the section that came */
    int added;
} Reader;

static void issue(ItemParse *parse, int line, const char *section, const char *text)
{
    ItemIssue *it;

    if (parse->issues == NULL || parse->issue_count >= parse->max_issues)
        return;
    it = &parse->issues[parse->issue_count++];
    it->line = line;
    snprintf(it->section, sizeof it->section, "%s", section);
    snprintf(it->text, sizeof it->text, "%s", text);
}

static int equal_no_case(const char *a, const char *b)
{
    for (;; a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;

        if (x >= 'A' && x <= 'Z')
            x = (unsigned char)(x + 32);
        if (y >= 'A' && y <= 'Z')
            y = (unsigned char)(y + 32);
        if (x != y)
            return 0;
        if (x == 0)
            return 1;
    }
}

/* A name of a section or of a file: it passes the file name rule of the game and has no space or colon. A colon would
 * break the key "<mod id>:<name>". */
static int name_ok(const char *name)
{
    return sr_name_ok(name) && strchr(name, ' ') == NULL && strchr(name, ':') == NULL;
}

static void reset_record(Reader *r)
{
    memset(&r->cur, 0, sizeof r->cur);
    r->seen = 0;
    r->bad = 0;
}

/* The keys of the own bullet: all four or none. Returns the number of keys that came, or -1 when the group is not whole. */
static int bullet_group(const Reader *r)
{
    int k, seen = 0, total = 0;

    for (k = 0; k < KEY_COUNT; k++)
        if (strncmp(keys[k].name, "bullet_", 7) == 0 && strcmp(keys[k].name, "bullet_type") != 0 &&
            strcmp(keys[k].name, "bullet_speed") != 0) {
            total++;
            if (r->seen & (1ul << k))
                seen++;
        }
    return seen == 0 || seen == total ? seen : -1;
}

/* Close the section that is open: a good one becomes a record. */
static void finish(Reader *r)
{
    ItemParse *parse = r->parse;
    int k, i;

    if (!r->open)
        return;
    r->open = 0;
    if (r->bad)
        return;
    for (k = 0; k < KEY_COUNT; k++)
        if (keys[k].required && !(r->seen & (1ul << k))) {
            char text[ITEM_ISSUE_TEXT_SIZE];

            snprintf(text, sizeof text, "the key %s is missing", keys[k].name);
            issue(parse, r->line, r->section, text);
            return;
        }
    switch (bullet_group(r)) {
    case -1:
        issue(parse, r->line, r->section, "the keys bullet_mass, bullet_drag, bullet_caliber and bullet_length come together");
        return;
    case 0:
        break;
    default:
        r->cur.own_bullet = 1;
        break;
    }
    for (i = 0; i < parse->count; i++)
        if (equal_no_case(parse->records[i].name, r->section)) {
            issue(parse, r->line, r->section, "the name is in the file twice");
            return;
        }
    if (parse->count >= parse->max) {
        issue(parse, r->line, r->section, "too many records");
        return;
    }
    snprintf(r->cur.name, sizeof r->cur.name, "%s", r->section);
    if (r->cur.title[0] == 0)
        snprintf(r->cur.title, sizeof r->cur.title, "%.*s", ITEM_RECORD_TITLE_SIZE - 1, r->section);
    parse->records[parse->count++] = r->cur;
    r->added++;
}

static char *trim(char *s)
{
    char *end;

    while (*s == ' ' || *s == '\t')
        s++;
    end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
        end--;
    *end = 0;
    return s;
}

/* A number with no letters after it, inside a range. */
static int read_number(const char *text, double min, double max, double *out)
{
    char *end;
    double v;

    if (*text == 0)
        return 0;
    v = strtod(text, &end);
    if (*end != 0 || !isfinite(v) || v < min || v > max)
        return 0;
    *out = v;
    return 1;
}

/* The title is plain text for the player: printable ASCII only. */
static int title_ok(const char *text)
{
    size_t i, n = strlen(text);

    if (n == 0 || n >= ITEM_RECORD_TITLE_SIZE)
        return 0;
    for (i = 0; i < n; i++)
        if ((unsigned char)text[i] < 32 || (unsigned char)text[i] > 126)
            return 0;
    return 1;
}

/* A list of names: printable ASCII, no longer than the field. */
static int list_ok(const char *text)
{
    size_t i, n = strlen(text);

    if (n == 0 || n >= ITEM_RECORD_LIST_SIZE)
        return 0;
    for (i = 0; i < n; i++)
        if ((unsigned char)text[i] < 32 || (unsigned char)text[i] > 126)
            return 0;
    return 1;
}

static void set_value(Reader *r, const Key *key, int index, char *value)
{
    char *base = (char *)&r->cur + key->offset;
    double v;

    switch (key->type) {
    case KEY_FLOAT:
        if (!read_number(value, key->min, key->max, &v))
            goto bad_value;
        *(float *)base = (float)v;
        break;
    case KEY_INT:
    case KEY_BOOL:
        if (!read_number(value, key->min, key->max, &v) || v != floor(v))
            goto bad_value;
        *(int *)base = (int)v;
        break;
    case KEY_VEC3: {
        char *part = value;
        int axis;

        for (axis = 0; axis < 3; axis++) {
            char *comma = strchr(part, ',');

            if ((comma == NULL) != (axis == 2))
                goto bad_value;
            if (comma != NULL)
                *comma = 0;
            if (!read_number(trim(part), key->min, key->max, &v))
                goto bad_value;
            ((float *)base)[axis] = (float)v;
            part = comma + 1;
        }
        break;
    }
    case KEY_SHOP: {
        /* 0 or 1, or a label of a shop: a to z, digits and the underscore. A label means 1. */
        ItemRecord *record = &r->cur;
        size_t i, n = strlen(value);

        record->shop_label[0] = 0;
        if (n == 1 && (value[0] == '0' || value[0] == '1')) {
            record->shop = value[0] - '0';
            break;
        }
        if (n == 0 || n >= CONTENT_SHOP_LABEL_SIZE)
            goto bad_value;
        for (i = 0; i < n; i++)
            if (!((value[i] >= 'a' && value[i] <= 'z') || (value[i] >= '0' && value[i] <= '9') || value[i] == '_'))
                goto bad_value;
        strcpy(record->shop_label, value);
        record->shop = 1;
        break;
    }
    case KEY_NAME:
        if (!name_ok(value) || strlen(value) >= ITEM_RECORD_NAME_SIZE)
            goto bad_value;
        strcpy(base, value);
        break;
    case KEY_LIST:
        if (!list_ok(value))
            goto bad_value;
        strcpy(base, value);
        break;
    case KEY_TITLE:
        if (!title_ok(value))
            goto bad_value;
        strcpy(base, value);
        break;
    }
    r->seen |= 1ul << index;
    return;
bad_value: {
    char text[ITEM_ISSUE_TEXT_SIZE];

    snprintf(text, sizeof text, "the value of %s is wrong", key->name);
    issue(r->parse, r->key_line, r->section, text);
    r->bad = 1;
}
}

static void read_line(Reader *r, char *line, int number)
{
    ItemParse *parse = r->parse;
    char *s = trim(line), *eq, *name, *value;
    int k;

    if (*s == 0 || *s == ';' || *s == '#')
        return;
    if (*s == '[') {
        size_t n = strlen(s);

        finish(r);
        r->open = 1;
        r->line = number;
        reset_record(r);
        r->section[0] = 0;
        if (s[n - 1] != ']' || n < 3 || n - 2 >= sizeof r->section) {
            r->bad = 1;
            issue(parse, number, "", "the header of a section is wrong");
            return;
        }
        s[n - 1] = 0;
        s++;
        if (!name_ok(s)) {
            r->bad = 1;
            issue(parse, number, "", "the name of a section is wrong");
            return;
        }
        strcpy(r->section, s);
        return;
    }
    if (!r->open) {
        issue(parse, number, "", "a key comes before the first section");
        return;
    }
    if (r->bad)
        return;
    eq = strchr(s, '=');
    if (eq == NULL) {
        r->bad = 1;
        issue(parse, number, r->section, "a line has no =");
        return;
    }
    *eq = 0;
    name = trim(s);
    value = trim(eq + 1);
    for (k = 0; k < KEY_COUNT; k++)
        if (equal_no_case(keys[k].name, name))
            break;
    if (k == KEY_COUNT) {
        r->bad = 1;
        issue(parse, number, r->section, "the key is unknown");
        return;
    }
    if (r->seen & (1ul << k)) {
        r->bad = 1;
        issue(parse, number, r->section, "the key comes twice");
        return;
    }
    if (parse->client && keys[k].server) {
        /* A client must not use a value of the server group. It checks the value and drops it. */
        double v;
        if (!read_number(value, keys[k].min, keys[k].max, &v)) {
            r->bad = 1;
            issue(parse, number, r->section, "the value is wrong");
            return;
        }
        r->seen |= 1ul << k;
        return;
    }
    r->key_line = number;
    set_value(r, &keys[k], k, value);
}

int item_records_parse(ItemParse *parse, const char *text, size_t length)
{
    Reader r;
    size_t pos = 0;
    int number = 0, sections = 0;
    char line[ITEM_LINE_MAX + 2];

    if (parse == NULL || text == NULL || length > ITEM_FILE_MAX_BYTES)
        return -1;
    memset(&r, 0, sizeof r);
    r.parse = parse;
    while (pos < length) {
        size_t start = pos, n;

        while (pos < length && text[pos] != '\n')
            pos++;
        n = pos - start;
        if (pos < length)
            pos++;
        number++;
        if (n > ITEM_LINE_MAX) {
            issue(parse, number, r.section, "a line is too long");
            r.bad = 1;
            continue;
        }
        memcpy(line, text + start, n);
        line[n] = 0;
        if (memchr(line, 0, n) != NULL || strlen(line) != n) {
            issue(parse, number, r.section, "a line has a zero byte");
            r.bad = 1;
            continue;
        }
        {
            const char *first = line;

            while (*first == ' ' || *first == '\t')
                first++;
            if (*first == '[' && ++sections > ITEM_FILE_MAX_SECTIONS) {
                issue(parse, number, "", "too many sections in a file");
                finish(&r);
                return r.added;
            }
        }
        read_line(&r, line, number);
    }
    finish(&r);
    return r.added;
}

const char *item_records_check(const char *text, size_t length, char *why, size_t why_size)
{
    ItemRecord *records = (ItemRecord *)calloc(ITEM_FILE_MAX_SECTIONS, sizeof *records);
    ItemIssue issues[4];
    ItemParse parse;
    int added;

    if (records == NULL)
        return "no memory";
    memset(&parse, 0, sizeof parse);
    parse.records = records;
    parse.max = ITEM_FILE_MAX_SECTIONS;
    parse.issues = issues;
    parse.max_issues = 4;
    added = item_records_parse(&parse, text, length);
    free(records);
    if (added < 0)
        return "the file is too long";
    if (parse.issue_count > 0) {
        if (why != NULL && why_size > 0)
            snprintf(why, why_size, "line %d, %s: %s", issues[0].line, issues[0].section, issues[0].text);
        return "a section is wrong";
    }
    if (added == 0)
        return "the file has no section";
    return NULL;
}

int item_records_shared_text(const char *text, size_t length, char *out, size_t size)
{
    size_t pos = 0, used = 0;

    while (pos < length) {
        size_t start = pos, n;
        char line[ITEM_LINE_MAX + 2];
        char *s, *eq;
        int drop = 0, k;

        while (pos < length && text[pos] != '\n')
            pos++;
        n = pos - start;
        if (pos < length)
            pos++;
        if (n <= ITEM_LINE_MAX) {
            memcpy(line, text + start, n);
            line[n] = 0;
            s = trim(line);
            eq = strchr(s, '=');
            if (*s != '[' && *s != ';' && *s != '#' && eq != NULL) {
                char name[ITEM_LINE_MAX + 2];

                *eq = 0;
                snprintf(name, sizeof name, "%s", trim(s));
                for (k = 0; k < KEY_COUNT; k++)
                    if (keys[k].server && equal_no_case(keys[k].name, name))
                        drop = 1;
                /* The server key of a vehicle record (src/common/vehicle_records.c) is not an item key. */
                if (equal_no_case("traffic", name))
                    drop = 1;
            }
        }
        if (drop)
            continue;
        if (used + (pos - start) + 1 > size)
            return -1;
        memcpy(out + used, text + start, pos - start);
        used += pos - start;
    }
    if (used + 1 > size)
        return -1;
    out[used] = 0;
    return (int)used;
}
