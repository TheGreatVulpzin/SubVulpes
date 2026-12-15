/* The chunks of a city file of version 7 (slice S5b, step 2 of docs/modular.md): the roles of the placed buildings, the
 * objects of the registry that stand in the map, the named spawn points and the meta pairs. The layout is in
 * docs/modular.md. The code works on memory only and needs no game file. */
#ifndef SR_CITY_CHUNKS_H
#define SR_CITY_CHUNKS_H

#include <stddef.h>
#include <stdint.h>

#include "building_chunks.h"
#include "chunk_file.h"

#define CITY_FILE_VERSION_CHUNKS 7
#define CITY_ROLES_MAX 256
#define CITY_PLACES_MAX 256
#define CITY_SPAWNS_MAX 256
#define CITY_META_MAX BUILDING_META_MAX
#define CITY_SPAWN_KINDS 3
#define CITY_POSITION_RANGE 2048.0f
#define CITY_HEADING_RANGE 100.0f
#define CITY_CHUNK_ISSUES 4
/* The most bytes of the trailer after the buildings. The game reads the file in one buffer of a fixed size. */
#define CITY_TRAILER_MAX (128 * 1024)

/* The role of one placed building. It replaces the role of the file of that building. */
typedef struct CityRole {
    uint32_t building; /* the index in the list of buildings of the city */
    int kind;
    int max_rows;
    char label[CHUNK_NAME_MAX + 1];
    char title[BUILDING_ROLE_TITLE_MAX + 1];
} CityRole;

/* An object of the registry that stands in the map (a prop or a car of a mod). */
typedef struct CityPlace {
    char key[CHUNK_KEY_MAX + 1];
    float pos[3];
    float heading; /* radians */
    uint32_t state;
} CityPlace;

/* A named spawn point. A name may come more than once: the server picks one of the points with that name. */
typedef struct CitySpawn {
    char name[CHUNK_NAME_MAX + 1];
    int kind; /* 0 human, 1 vehicle, 2 item */
    float pos[3];
    float heading; /* radians */
} CitySpawn;

typedef struct CityChunks {
    int role_count;
    CityRole roles[CITY_ROLES_MAX];
    int place_count;
    CityPlace places[CITY_PLACES_MAX];
    int spawn_count;
    CitySpawn spawns[CITY_SPAWNS_MAX];
    int meta_count;
    BuildingMeta meta[CITY_META_MAX];
    /* One text for each chunk that was refused. A refused chunk leaves its part empty. */
    int issue_count;
    char issues[CITY_CHUNK_ISSUES][96];
} CityChunks;

/* Read the trailer that follows the body of a file of version 7. "num_buildings" is the number of buildings in the body: a
 * role must point at one of them. A framing error (a length past the end, a tag twice) refuses the whole trailer. A bad value
 * refuses that chunk only. Every refusal is an issue. Return the number of issues. */
int city_chunks_read(const uint8_t *trailer, size_t size, uint32_t num_buildings, CityChunks *out);

/* The role of the placed building with this index, or NULL. */
const CityRole *city_chunks_role(const CityChunks *chunks, uint32_t building);

/* The spawn points with a name, in file order: the number of them, and the one at "index" (NULL past the last). */
int city_chunks_spawn_count(const CityChunks *chunks, const char *name);
const CitySpawn *city_chunks_spawn(const CityChunks *chunks, const char *name, int index);

#endif /* SR_CITY_CHUNKS_H */
