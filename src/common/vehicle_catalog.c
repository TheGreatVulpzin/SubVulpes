/* The catalog of the new vehicle types. See vehicle_catalog.h. */
#include "vehicle_catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void note(VehicleCatalog *catalog, const char *mod, const char *file, const char *text)
{
    if (catalog->issue_count < VEHICLE_CATALOG_ISSUES)
        snprintf(catalog->issues[catalog->issue_count], sizeof catalog->issues[0], "mod %s, %s: %s", mod, file, text);
    catalog->issue_count++;
}

int vehicle_catalog_build(VehicleCatalog *catalog, const ItemSource *sources, int count, ItemReadFn read, void *context,
                          int client)
{
    VehicleRecord *records;
    VehicleIssue issues[VEHICLE_CATALOG_ISSUES];
    char *text, *filtered;
    int total = 0, s;

    memset(catalog, 0, sizeof *catalog);
    if (sources == NULL || count <= 0 || read == NULL)
        return 0;
    records = (VehicleRecord *)calloc(VEHICLE_FILE_MAX_SECTIONS, sizeof *records);
    text = (char *)malloc(ITEM_FILE_MAX_BYTES + 1);
    filtered = (char *)malloc(ITEM_FILE_MAX_BYTES + 1);
    if (records == NULL || text == NULL || filtered == NULL) {
        free(records);
        free(text);
        free(filtered);
        return 0;
    }
    for (s = 0; s < count; s++) {
        VehicleParse parse;
        int length, sections, added, r, k;

        if (!sources[s].content)
            continue;
        length = read(context, sources[s].file, text, ITEM_FILE_MAX_BYTES);
        if (length < 0) {
            note(catalog, sources[s].mod, sources[s].file, "the file cannot be read");
            continue;
        }
        length = content_filter(text, (size_t)length, CONTENT_TYPE_VEHICLE, filtered, ITEM_FILE_MAX_BYTES + 1, &sections, NULL);
        if (length < 0) {
            note(catalog, sources[s].mod, sources[s].file, "the file is too long");
            continue;
        }
        memset(&parse, 0, sizeof parse);
        parse.records = records;
        parse.max = VEHICLE_FILE_MAX_SECTIONS;
        parse.issues = issues;
        parse.max_issues = VEHICLE_CATALOG_ISSUES;
        parse.client = client;
        added = vehicle_records_parse(&parse, filtered, (size_t)length);
        if (added < 0) {
            note(catalog, sources[s].mod, sources[s].file, "the file is too long");
            continue;
        }
        for (k = 0; k < parse.issue_count && k < VEHICLE_CATALOG_ISSUES; k++) {
            char why[VEHICLE_ISSUE_TEXT_SIZE + VEHICLE_RECORD_NAME_SIZE + 24];

            snprintf(why, sizeof why, "line %d, section %s: %s", issues[k].line, issues[k].section, issues[k].text);
            note(catalog, sources[s].mod, sources[s].file, why);
        }
        for (r = 0; r < added; r++) {
            int e, twice = 0;

            for (e = 0; e < catalog->count && e < CONTENT_NEW_VEHICLE_TYPES; e++)
                if (equal_no_case(catalog->entries[e].mod, sources[s].mod) &&
                    equal_no_case(catalog->entries[e].record.name, records[r].name))
                    twice = 1;
            if (twice) {
                note(catalog, sources[s].mod, sources[s].file, "the name is in the mod twice");
                continue;
            }
            total++;
            if (catalog->count < CONTENT_NEW_VEHICLE_TYPES) {
                snprintf(catalog->entries[catalog->count].mod, sizeof catalog->entries[0].mod, "%s", sources[s].mod);
                catalog->entries[catalog->count].record = records[r];
                catalog->count++;
            }
        }
    }
    free(records);
    free(text);
    free(filtered);
    if (total > CONTENT_NEW_VEHICLE_TYPES) {
        memset(catalog->entries, 0, sizeof catalog->entries);
        catalog->count = 0;
        catalog->full = 1;
        note(catalog, "", "", "too many vehicle records, the catalog is empty");
    }
    return catalog->count;
}

int vehicle_catalog_find(const VehicleCatalog *catalog, const char *mod, const char *name)
{
    int i;

    if (mod == NULL || name == NULL)
        return -1;
    for (i = 0; i < catalog->count; i++)
        if (equal_no_case(catalog->entries[i].mod, mod) && equal_no_case(catalog->entries[i].record.name, name))
            return CONTENT_OBJECT_TYPES_BASE + i;
    return -1;
}
