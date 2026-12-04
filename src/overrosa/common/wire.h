/* The UDP packets of OverRosa: the ring (server to client) and the answer (client to server) of the
 * handshake, and the game packets of slice S2 (server to client): a sound at a place, a sound to the
 * player and a screen widget. The host and the client use the same code. See docs/protocol.md. The
 * fields are little endian. The code reads only from a buffer with a known length. */
#ifndef SR_WIRE_H
#define SR_WIRE_H

#include <stddef.h>
#include <stdint.h>

#define WIRE_TYPE_JOIN 2
#define WIRE_TYPE_RING 0x40
#define WIRE_TYPE_ANSWER 0x41
#define WIRE_RING_SIZE 21
#define WIRE_ANSWER_SIZE 22
#define WIRE_JOIN_SIZE 46
#define WIRE_API 1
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
#define WIRE_GAME_PACKET_MAX WIRE_WIDGET_SIZE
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
#define WIRE_BUDGET_MS 1000u
#define WIRE_SOUNDS_PER_SECOND 20
#define WIRE_WIDGETS_PER_SECOND 8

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

#endif /* SR_WIRE_H */
