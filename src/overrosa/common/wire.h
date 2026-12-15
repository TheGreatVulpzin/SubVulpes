/* The UDP packets of OverRosa: the ring (server to client) and the answer (client to server) of the
 * handshake, and the game packets of slice S2 (server to client): a sound at a place, a sound to the
 * player and a screen widget. The host and the client use the same code. See docs/protocol.md. The
 * fields are little endian. The code reads only from a buffer with a known length. */
#ifndef SR_WIRE_H
#define SR_WIRE_H

#include <stddef.h>
#include <stdint.h>

#include "content_limits.h"

#define WIRE_TYPE_JOIN 2
#define WIRE_TYPE_RING 0x40
#define WIRE_TYPE_ANSWER 0x41
#define WIRE_RING_SIZE 21
#define WIRE_ANSWER_SIZE 22
#define WIRE_JOIN_SIZE 46
/* The version of the protocol. A peer talks the lower of its own version and the version of the other peer.
 * Version 1: the first one. Version 2: the item type is wide in the shop rows and in event 5 (CONTENT_WIRE_WIDE_TYPE_BITS). */
#define WIRE_API 2
#define WIRE_API_WIDE_ITEMS 2
#define WIRE_SESSION_SIZE 8

/* Ring flags and answer flags. */
#define WIRE_RING_HAS_MODS 1
#define WIRE_ANSWER_CAN_LOAD_MAPS 1
/* The client reads the game packets of slice S2. The host sends them only to such a client. */
#define WIRE_ANSWER_GAME_PACKETS 2

/* The game packets of slice S2. Each one has an exact size. */
#define WIRE_TYPE_SOUND_AT 0x42
#define WIRE_TYPE_SOUND_TO 0x43
#define WIRE_TYPE_WIDGET 0x44
#define WIRE_SOUND_AT_SIZE 27
#define WIRE_SOUND_TO_SIZE 15
#define WIRE_WIDGET_SIZE 59
/* The scene packets of slice S2b. */
#define WIRE_TYPE_EFFECT 0x45
#define WIRE_TYPE_LOOK 0x46
#define WIRE_TYPE_CAMERA 0x47
#define WIRE_TYPE_TINT 0x48
#define WIRE_TYPE_SKY 0x49
#define WIRE_TYPE_MARKER 0x4a
#define WIRE_TYPE_TAG 0x4b
#define WIRE_TYPE_TEXT 0x4c
#define WIRE_TYPE_TAG_SHOW 0x4d
#define WIRE_TYPE_SCENE_LAST WIRE_TYPE_TAG_SHOW
#define WIRE_EFFECT_SIZE 37
#define WIRE_LOOK_SIZE 12
#define WIRE_CAMERA_SIZE 39
#define WIRE_TINT_SIZE 11
#define WIRE_SKY_SIZE 15
#define WIRE_MARKER_SIZE 40
#define WIRE_TAG_SIZE 70
#define WIRE_TEXT_SIZE 113
#define WIRE_TAG_SHOW_SIZE 10
#define WIRE_GAME_PACKET_MAX WIRE_TEXT_SIZE
/* The limits of the fields. A value outside them makes the whole packet bad. */
#define WIRE_PLACE_MAX 100000.0f
#define WIRE_GAIN_MAX 1.0f
#define WIRE_PITCH_MAX 2.0f
#define WIRE_WIDGET_SLOTS 4
#define WIRE_WIDGET_TENTHS_MAX 600
#define WIRE_WIDGET_BAR_MAX 1000
/* The text of a widget: at most 47 printable ASCII characters, then zero bytes up to the end. */
#define WIRE_WIDGET_TEXT_SIZE 48
/* The budget of one client in one second. The host makes no packet above it, and the client ignores a packet above
 * it, so a server cannot flood the sound sources or the screen. These are start values. */
#define WIRE_BUDGET_MS ((unsigned)CONTENT_BUDGET_MS)
#define WIRE_SOUNDS_PER_SECOND CONTENT_SOUNDS_PER_SECOND
#define WIRE_WIDGETS_PER_SECOND CONTENT_WIDGETS_PER_SECOND
#define WIRE_EFFECTS_PER_SECOND CONTENT_EFFECTS_PER_SECOND
#define WIRE_TAGS_PER_SECOND CONTENT_TAGS_PER_SECOND
#define WIRE_TEXTS_PER_SECOND CONTENT_TEXT_PER_SECOND
#define WIRE_SCENE_PER_SECOND CONTENT_SCENE_PER_SECOND

/* The limits of the scene packets. */
#define WIRE_EFFECT_COUNT_MAX 32
#define WIRE_EFFECT_SCALE_MIN 0.1f
#define WIRE_EFFECT_SCALE_MAX 10.0f
#define WIRE_LOOK_INDEX_MAX 4096
#define WIRE_CAMERA_TENTHS_MAX 600
/* A tint, a sky and a marker stay up to one hour (until a clear or a new one). */
#define WIRE_SCENE_TENTHS_MAX 36000
#define WIRE_TINT_ALPHA_MAX 200
#define WIRE_FOG_MIN 16.0f
#define WIRE_FOG_MAX 4000.0f
#define WIRE_HOURS_PER_DAY 24.0f
#define WIRE_MARKER_SLOTS 8
#define WIRE_MARKER_TEXT_SIZE 16
/* A tag slot for each entity of the tables (WIRE_LOOK_INDEX_MAX), so a server can label every human, item and object. */
#define WIRE_TAG_SLOTS 4096
#define WIRE_TAG_TEXT_SIZE 32
#define WIRE_TEXT_TEXT_SIZE 96
#define WIRE_TEXT_TENTHS_MAX 600
/* The style of a text. The size is a number of sixteenths of the normal size: 16 is the normal size. */
#define WIRE_STYLE_SIZE_MIN 4
#define WIRE_STYLE_SIZE_MAX 64
#define WIRE_STYLE_FONTS 2
#define WIRE_TAG_FAR_DEFAULT 48.0f
#define WIRE_TAG_FADE_MAX 50
#define WIRE_TAG_CONE_MAX 180

typedef struct WireRing {
    uint8_t api;
    uint8_t flags;
    uint32_t number;
    uint8_t session[WIRE_SESSION_SIZE];
    uint16_t http_port;
} WireRing;

typedef struct WireAnswer {
    uint8_t api;
    uint8_t client[3];
    uint8_t flags;
    uint32_t number;
    uint8_t session[WIRE_SESSION_SIZE];
} WireAnswer;

/* A sound of the sound registry. "at_place" 1: the sound plays at "place" in the world (WIRE_TYPE_SOUND_AT).
 * "at_place" 0: the sound plays at the listener (WIRE_TYPE_SOUND_TO), and "place" is 0. */
typedef struct WireSound {
    uint16_t sound;
    uint8_t at_place;
    float place[3];
    float gain;
    float pitch;
} WireSound;

typedef enum WireWidgetKind {
    /* Remove the widget of the slot. The value, the time and the text are 0. */
    WIRE_WIDGET_CLEAR,
    /* A line of text. */
    WIRE_WIDGET_MESSAGE,
    /* A bar: the value is from 0 to WIRE_WIDGET_BAR_MAX, the text is its label. */
    WIRE_WIDGET_BAR,
    /* A picture: the value is a number of the texture registry, the text is its label. */
    WIRE_WIDGET_ICON,
    WIRE_WIDGET_KIND_COUNT
} WireWidgetKind;

/* A widget in one of WIRE_WIDGET_SLOTS slots. It stays for "tenths" tenths of a second (1 up to
 * WIRE_WIDGET_TENTHS_MAX), or until another widget takes its slot. */
typedef struct WireWidget {
    uint8_t kind;
    uint8_t slot;
    uint16_t tenths;
    uint16_t value;
    char text[WIRE_WIDGET_TEXT_SIZE];
} WireWidget;

typedef enum WireEffectKind {
    WIRE_EFFECT_SMOKE,
    WIRE_EFFECT_SPARKS,
    WIRE_EFFECT_BLOOD,
    WIRE_EFFECT_DUST,
    WIRE_EFFECT_FLASH,
    WIRE_EFFECT_KIND_COUNT
} WireEffectKind;

/* A short effect. "dir" has each part from -1 to 1. "texture" 0: the client draws it with its own particle code. Else it is
 * a number of the texture registry, and the client draws each particle as a flat picture that turns to the camera. */
typedef struct WireEffect {
    uint8_t kind;
    uint8_t count;
    uint16_t texture;
    float scale;
    float place[3];
    float dir[3];
} WireEffect;

typedef enum WireLookEntity {
    WIRE_LOOK_HUMAN = 1,
    WIRE_LOOK_ITEM,
    WIRE_LOOK_OBJECT,
    WIRE_LOOK_ENTITY_COUNT
} WireLookEntity;

/* The model and the texture that the client draws on an entity. A number is 0 (the base file) or a number of the
 * model registry or of the texture registry. A human takes a texture only. Both 0 take the look away. The collision and the simulation never
 * change. */
typedef struct WireLook {
    uint8_t entity;
    uint16_t index;
    uint16_t model;
    uint16_t texture;
} WireLook;

typedef enum WireCameraKind {
    /* Take every camera effect away. */
    WIRE_CAMERA_CLEAR,
    /* Shake: "strength" is from 0 (excluded) to 1. */
    WIRE_CAMERA_SHAKE,
    /* A fade of the screen to "color": "strength" is the most alpha, from 0 (excluded) to 1. */
    WIRE_CAMERA_FADE,
    /* Look from "pos" at "target" until the time is over or the player presses the menu key. */
    WIRE_CAMERA_HOLD,
    WIRE_CAMERA_KIND_COUNT
} WireCameraKind;

typedef struct WireCamera {
    uint8_t kind;
    float strength;
    uint16_t tenths;
    uint8_t color[3];
    float pos[3];
    float target[3];
} WireCamera;

/* A color over the screen. A clear has all fields 0. Else alpha is from 1 to WIRE_TINT_ALPHA_MAX, so the player
 * always sees through it. */
typedef struct WireTint {
    uint8_t rgba[4];
    uint16_t tenths;
} WireTint;

typedef enum WireSkyKind {
    WIRE_SKY_CLEAR,
    /* Fog: "value" is the distance of the fog (WIRE_FOG_MIN up to WIRE_FOG_MAX), "color" its color. */
    WIRE_SKY_FOG,
    /* The color of the sky. */
    WIRE_SKY_COLOR,
    /* The hour of the day that the client draws: "value" from 0 to WIRE_HOURS_PER_DAY (excluded). */
    WIRE_SKY_HOUR,
    WIRE_SKY_KIND_COUNT
} WireSkyKind;

typedef struct WireSky {
    uint8_t kind;
    float value;
    uint8_t color[3];
    uint16_t tenths;
} WireSky;

typedef enum WireMarkerKind {
    WIRE_MARKER_CLEAR,
    /* A mark over a place of the world. */
    WIRE_MARKER_PLACE,
    /* An arrow on the screen that points to a place. */
    WIRE_MARKER_ARROW,
    WIRE_MARKER_KIND_COUNT
} WireMarkerKind;

typedef struct WireMarker {
    uint8_t kind;
    uint8_t slot;
    uint16_t tenths;
    float place[3];
    uint8_t color[3];
    char text[WIRE_MARKER_TEXT_SIZE];
} WireMarker;

/* How a text is drawn. The same style is in a tag and in a text message. A field that a flag does not use is 0. */
typedef enum WireStyleFlag {
    WIRE_STYLE_SHADOW = 1,
    WIRE_STYLE_OUTLINE = 2,
    /* A dark box behind the text, with "box_alpha". */
    WIRE_STYLE_BOX = 4,
    /* The text goes on and off twice in a second. */
    WIRE_STYLE_BLINK = 8,
    /* The text moves up and down a little. */
    WIRE_STYLE_BOB = 16,
    /* The text grows and shrinks a little. */
    WIRE_STYLE_PULSE = 32,
    /* The place of a text on the screen (bits 6 and 7): 0 left, 1 center, 2 right. A tag ignores it. */
    WIRE_STYLE_ALIGN_SHIFT = 6,
    WIRE_STYLE_ALL = 63 | (3 << WIRE_STYLE_ALIGN_SHIFT)
} WireStyleFlag;

typedef struct WireStyle {
    uint8_t font; /* 0 the large font of the game, 1 the small font */
    uint8_t size; /* WIRE_STYLE_SIZE_MIN up to WIRE_STYLE_SIZE_MAX, 16 is normal */
    uint16_t flags; /* WireStyleFlag */
    uint8_t alpha; /* 1 up to 255 */
    uint8_t box_alpha; /* 1 up to 255 with WIRE_STYLE_BOX, else 0 */
} WireStyle;

typedef enum WireTagKind {
    WIRE_TAG_CLEAR,
    /* A text over the head of a human, over an item or over an object, by its number in the game. */
    WIRE_TAG_HUMAN,
    WIRE_TAG_ITEM,
    WIRE_TAG_OBJECT,
    /* A text at a place of the world. */
    WIRE_TAG_PLACE,
    WIRE_TAG_KIND_COUNT
} WireTagKind;

/* A line of text that the client draws in the world, next to the name tags of the game. An entity tag follows the
 * entity and goes away when the entity is gone. "index" is the entity number (0 for a place). The client shows and hides
 * a tag by the rules, with no packet: "near" (units, 0 for none) hides it when the camera is closer, "far" (units divided
 * by 2, 0 for WIRE_TAG_FAR_DEFAULT) hides it when the camera is farther, "cone" (degrees, 0 for none) shows it only when
 * the camera looks within that angle of it, and "fade" (tenths of a second) fades it in and out. "hidden" 1 keeps the tag
 * in its slot with no draw (see WireTagShow). */
typedef struct WireTag {
    uint8_t kind;
    uint16_t slot;
    uint16_t index;
    uint16_t tenths;
    float place[3];
    uint8_t color[3];
    WireStyle style;
    uint8_t near_units;
    uint8_t far_units;
    uint8_t cone;
    uint8_t fade;
    uint8_t hidden;
    char text[WIRE_TAG_TEXT_SIZE];
} WireTag;

/* Hide or show "count" tags that start at the slot "first", with no new text. A slot with no tag is skipped. */
typedef struct WireTagShow {
    uint16_t first;
    uint16_t count;
    uint8_t hidden;
} WireTagShow;

typedef enum WireTextKind {
    /* Take every text message away. */
    WIRE_TEXT_CLEAR,
    /* A big line in the middle of the screen. */
    WIRE_TEXT_TITLE,
    /* A line under the title. */
    WIRE_TEXT_SUBTITLE,
    /* A line near the bottom of the screen. */
    WIRE_TEXT_ACTIONBAR,
    /* A short note at the top that stays for its time. Up to 4 are on the screen: a new one pushes the oldest out. */
    WIRE_TEXT_TOAST,
    /* A line of a list on the side of the screen. Up to 8 are on the screen. */
    WIRE_TEXT_FEED,
    WIRE_TEXT_KIND_COUNT
} WireTextKind;

typedef struct WireText {
    uint8_t kind;
    uint16_t tenths;
    uint8_t color[3];
    WireStyle style;
    char text[WIRE_TEXT_TEXT_SIZE];
} WireText;

/* Say if a packet starts with the magic of the game and has a type byte. Return the type, or -1. */
int wire_type(const uint8_t *packet, size_t length);

void wire_ring_write(uint8_t out[WIRE_RING_SIZE], const WireRing *ring);

/* Read a ring. Return 1 only for a packet of at least WIRE_RING_SIZE bytes with the right type and an
 * api from 1 up. The bytes after the first WIRE_RING_SIZE are skipped, so a later api can add fields there. */
int wire_ring_read(const uint8_t *packet, size_t length, WireRing *ring);

void wire_answer_write(uint8_t out[WIRE_ANSWER_SIZE], const WireAnswer *answer);

/* The same for an answer: exactly WIRE_ANSWER_SIZE bytes, the right type, an api from 1 up. */
int wire_answer_read(const uint8_t *packet, size_t length, WireAnswer *answer);

/* Write a sound packet. Return its length, or 0 when the room is too small or a field breaks the rules of
 * wire_sound_read. */
size_t wire_sound_write(uint8_t *out, size_t room, const WireSound *sound);

/* Read a sound packet: exactly WIRE_SOUND_AT_SIZE bytes of type WIRE_TYPE_SOUND_AT, or exactly
 * WIRE_SOUND_TO_SIZE bytes of type WIRE_TYPE_SOUND_TO. The sound is in the free range of the sound table, the
 * place is finite and inside WIRE_PLACE_MAX, the gain is from 0 to WIRE_GAIN_MAX and the pitch is above 0 and
 * up to WIRE_PITCH_MAX. Return 1 for a good packet. A bad packet leaves "sound" filled with zeros. */
int wire_sound_read(const uint8_t *packet, size_t length, WireSound *sound);

/* Write a widget packet. Return WIRE_WIDGET_SIZE, or 0 when the room is too small or a field breaks the rules
 * of wire_widget_read. */
size_t wire_widget_write(uint8_t *out, size_t room, const WireWidget *widget);

/* Read a widget packet: exactly WIRE_WIDGET_SIZE bytes of type WIRE_TYPE_WIDGET, a known kind, a slot below
 * WIRE_WIDGET_SLOTS and a text as WIRE_WIDGET_TEXT_SIZE says. A clear has no value, no time and no text. Any
 * other kind has a time from 1 up to WIRE_WIDGET_TENTHS_MAX. A bar has a value up to WIRE_WIDGET_BAR_MAX, and an
 * icon a number of the texture registry. Return 1 for a good packet. A bad packet leaves "widget" filled with
 * zeros. */
int wire_widget_read(const uint8_t *packet, size_t length, WireWidget *widget);

/* The scene packets of slice S2b. Each writer returns the length of the packet, or 0 when the room is too small or a
 * field breaks the rules of its reader. Each reader needs the exact size and the type, finite floats inside the limits,
 * and zero in each field that the kind does not use. Return 1 for a good packet. A bad packet leaves the struct
 * filled with zeros. */
size_t wire_effect_write(uint8_t *out, size_t room, const WireEffect *effect);
int wire_effect_read(const uint8_t *packet, size_t length, WireEffect *effect);
size_t wire_look_write(uint8_t *out, size_t room, const WireLook *look);
int wire_look_read(const uint8_t *packet, size_t length, WireLook *look);
size_t wire_camera_write(uint8_t *out, size_t room, const WireCamera *camera);
int wire_camera_read(const uint8_t *packet, size_t length, WireCamera *camera);
size_t wire_tint_write(uint8_t *out, size_t room, const WireTint *tint);
int wire_tint_read(const uint8_t *packet, size_t length, WireTint *tint);
size_t wire_sky_write(uint8_t *out, size_t room, const WireSky *sky);
int wire_sky_read(const uint8_t *packet, size_t length, WireSky *sky);
size_t wire_marker_write(uint8_t *out, size_t room, const WireMarker *marker);
int wire_marker_read(const uint8_t *packet, size_t length, WireMarker *marker);
size_t wire_tag_write(uint8_t *out, size_t room, const WireTag *tag);
int wire_tag_read(const uint8_t *packet, size_t length, WireTag *tag);
size_t wire_text_write(uint8_t *out, size_t room, const WireText *text);
int wire_text_read(const uint8_t *packet, size_t length, WireText *text);
size_t wire_tag_show_write(uint8_t *out, size_t room, const WireTagShow *show);
int wire_tag_show_read(const uint8_t *packet, size_t length, WireTagShow *show);

#endif /* SR_WIRE_H */
