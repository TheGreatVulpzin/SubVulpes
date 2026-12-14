/* The limits of the content of OverRosa: table sizes, registry ranges and budgets. One file, so the
 * owner can change a limit in one line (docs/modular.md, rule 10). The host, the pack tool, the client,
 * the server and the benchmark tool read these names. The name is not limits.h, because that name
 * would hide the standard header <limits.h> in a folder of the include path.
 *
 * The capacities of the original game stay in src/include/sr_limits.h. The tools of the reverse
 * engineering check that file against the original image, so it never changes. */
#ifndef CONTENT_LIMITS_H
#define CONTENT_LIMITS_H

/* Item types. The native client and the native server hold this many item types. Each type
 * holds one fits_in entry for each type, so the table grows with the square of this number
 * (docs/modular-audit.md, "Where the item number travels"). */
#define CONTENT_ITEM_TYPES 1024
/* The base game sets up the item types below this number. */
#define CONTENT_ITEM_TYPES_BASE 27
/* The shop rows and the HUD hold an item type in 8 bits, so the new item types of the records (S3) end at 256. */
#define CONTENT_ITEM_TYPES_WIRE 256
#define CONTENT_NEW_ITEM_TYPES (CONTENT_ITEM_TYPES_WIRE - CONTENT_ITEM_TYPES_BASE)

/* The widths of the item type in the packets. The narrow widths are the ones of the original game: a vanilla
 * client and a vanilla server use only these. The wide width is for two OverRosa peers that agree on the protocol
 * version WIRE_API_WIDE_ITEMS (docs/protocol.md). A table above the wide width needs a wider field. */
#define CONTENT_WIRE_SHOP_TYPE_BITS 8  /* the rows of a shop (type 5 packet, menu 10) */
#define CONTENT_WIRE_ITEM_TYPE_BITS 9  /* event 5: bits 11 to 19 of the item key */
#define CONTENT_WIRE_ID_BITS 8         /* the human and the item of a voice slot */
#define CONTENT_WIRE_WIDE_ID_BITS 10   /* the same two fields, between two peers of version 2 */
#define CONTENT_WIRE_WIDE_TYPE_BITS 16 /* the same two fields, between two peers of version 2 */

/* The offer and the session. The offer is the text that the host sends to a client (docs/protocol.md). A file that
 * the host or the client finds over a limit is left out or refused. A limit that a hostile server could use to make the
 * client allocate is checked before the allocation. */
#define CONTENT_OFFER_MAX_BYTES (16 * 1024 * 1024) /* the text of the offer */
#define CONTENT_MAX_MODS 16                        /* mods in one offer and in one session (at most 32: a choice is 32 bits) */
#define CONTENT_MOD_FILES 65536                    /* files in one mod */
#define CONTENT_SESSION_FILES 65536                /* files in one mod of a session */
#define CONTENT_SHOP_LABEL_SIZE 32                 /* bytes of the label of a shop, with the end (docs/modular.md, S5b) */
#define CONTENT_FOLDER_ENTRIES 65536                /* entries in one folder of a mod (the host lists it in memory) */
#define CONTENT_FILE_BYTES (16u * 1024u * 1024u)   /* one file */
#define CONTENT_MOD_BYTES (256u * 1024u * 1024u)   /* the files of one mod */
#define CONTENT_TOTAL_BYTES (1024ull * 1024ull * 1024ull) /* the files of one offer */
/* The choice of mods is one bit for each mod in 32 bits (offer_memory.c). */
typedef char content_max_mods_check[CONTENT_MAX_MODS >= 1 && CONTENT_MAX_MODS <= 32 ? 1 : -1];

/* The download. A client asks for many small files in one request (POST /overrosa/v1/assets, docs/protocol.md): a batch holds
 * at most this many files and bytes, and a client downloads with this many connections at the same time. The text of the
 * request holds 65 bytes for each file, so the count must fit in the request limit of the host (16 KB). */
#define CONTENT_BATCH_FILES 240
#define CONTENT_BATCH_BYTES (8 * 1024 * 1024)
#define CONTENT_DOWNLOAD_THREADS 6
/* A file up to this size goes in a batch. A bigger file has its own request, so a thread can show its progress. */
#define CONTENT_BATCH_SMALL_BYTES (256 * 1024)
typedef char content_batch_files_check[CONTENT_BATCH_FILES * 65 <= 16 * 1024 ? 1 : -1];

/* The client draws the shadows of the buildings as volumes. A scene with very many buildings needs more vertices than the
 * original list of 262144 held, and the extra vertices went over the variables that follow the list (a crash in the
 * draw of the selected item). When the list is full, the frame drops the rest of the shadow faces. */
#define CONTENT_SHADOW_VERTICES 1048576

/* The windows of the vehicles that one frame draws. A vehicle has up to 64 windows, so the list can be full: the frame
 * draws no more windows then. */
#define CONTENT_WINDOW_QUADS 16384

/* The registries of S1: the free ranges of the tables of the game (docs/modular-audit.md). */
#define CONTENT_REGISTRY_MAX 16384
#define CONTENT_SOUND_FIRST 47
#define CONTENT_SOUND_TABLE 8192
#define CONTENT_TEXTURE_FIRST 1024
#define CONTENT_TEXTURE_REGISTRY_END 16384
#define CONTENT_MODEL_FIRST 485
#define CONTENT_MODEL_REGISTRY_END 8192

/* Items and objects (vehicles). The original game holds 1024 of each. The native build holds CONTENT_ITEMS and
 * CONTENT_OBJECTS. The index of an item or an object is a 10 bit field in the packets, and 12 bits between two peers of
 * version 2. The value with all bits set means "none" there, so the last usable index is 4094. A server uses an index
 * of CONTENT_ITEMS_BASE or CONTENT_OBJECTS_BASE or more only when every connected peer talks the wide protocol
 * (WIRE_API_WIDE_ITEMS): the original client holds 1024 of each (docs/world-limits.md). */
#define CONTENT_ITEMS 4095
#define CONTENT_ITEMS_BASE 1024
#define CONTENT_OBJECTS 2048
#define CONTENT_OBJECTS_BASE 1024
#define CONTENT_WIRE_INDEX_BITS 10      /* an item or an object in the packets of the original game */
#define CONTENT_WIRE_WIDE_INDEX_BITS 12 /* the same fields, between two peers of version 2 */

/* Object types. The original game holds 128 and defines 14. A record is 0x828c bytes, so the table of the native build
 * costs about 17 MB for 512 types. The type of a new object has 8 bits in event 3, and CONTENT_WIRE_WIDE_INDEX_BITS between
 * two peers of version 2. A peer of the original game gets a type of CONTENT_OBJECT_TYPES_BASE or more as type 0. */
#define CONTENT_OBJECT_TYPES 512
#define CONTENT_OBJECT_TYPES_BASE 128
/* The types of the vehicles of the mods are CONTENT_OBJECT_TYPES_BASE plus the place in the catalog. */

/* Humans. The original game holds 512 humans, draws 256 and sends 128 (docs/world-limits.md). The native build holds
 * CONTENT_HUMANS. A human index is a 10 bit field in the packets and the value 1023 means "none" there, so the last
 * usable index is 1022. A server uses an index of CONTENT_HUMANS_BASE or more only when every connected peer talks
 * the wide protocol (WIRE_API_WIDE_ITEMS): the original client holds CONTENT_HUMANS_BASE humans. */
#define CONTENT_HUMANS 1023
#define CONTENT_HUMANS_BASE 512
/* The original game draws the first CONTENT_HUMAN_MODELS_BASE humans (one model each) and has a texture for the first
 * CONTENT_HUMAN_TEXTURES_BASE. A human above them gets a slot of the table above the registries. */
#define CONTENT_HUMAN_MODELS_BASE 256
#define CONTENT_HUMAN_TEXTURES_BASE 512
#define CONTENT_HUMAN_MODELS_EXTRA (CONTENT_HUMANS - CONTENT_HUMAN_MODELS_BASE)
#define CONTENT_HUMAN_TEXTURES_EXTRA (CONTENT_HUMANS - CONTENT_HUMAN_TEXTURES_BASE)
/* The tables hold the registry range and then the slots of the extra humans. */
/* The models of the vehicle types that the mods add. Each type makes its mesh from its particles, so the models are not in the
 * registry: they have the last slots of the table. */
#define CONTENT_NEW_VEHICLE_TYPES 64
#define CONTENT_MODEL_VEHICLE_FIRST (CONTENT_MODEL_REGISTRY_END + CONTENT_HUMAN_MODELS_EXTRA)
#define CONTENT_MODEL_TABLE (CONTENT_MODEL_VEHICLE_FIRST + CONTENT_NEW_VEHICLE_TYPES)
#define CONTENT_TEXTURE_END (CONTENT_TEXTURE_REGISTRY_END + CONTENT_HUMAN_TEXTURES_EXTRA)
#define CONTENT_MODEL_HUMAN_FIRST CONTENT_MODEL_REGISTRY_END
#define CONTENT_TEXTURE_HUMAN_FIRST CONTENT_TEXTURE_REGISTRY_END

/* Models: the arrays of the model in work hold this many vertices and triangles. setupmodel keeps the render vertices of a model
 * above 8192 triangles in an array of its own. */
#define CONTENT_MODEL_MAX_VERTS 8192
#define CONTENT_MODEL_MAX_TRIS 8192

/* The game packets of S2: the budget of one client in one window. */
#define CONTENT_BUDGET_MS 1000
#define CONTENT_SOUNDS_PER_SECOND 20
#define CONTENT_WIDGETS_PER_SECOND 8
/* Slice S2b: effects have the budget of sounds. The other scene packets (look, camera, tint, sky, marker) share one budget. */
#define CONTENT_EFFECTS_PER_SECOND 20
#define CONTENT_SCENE_PER_SECOND 8
/* Tags have a budget of their own (a server can label many entities), and so do the text messages. */
#define CONTENT_TAGS_PER_SECOND 240
#define CONTENT_TEXT_PER_SECOND 20

#endif
