/* The ring and the answer of the handshake, and the game packets of slice S2. */
#include "wire.h"

#include <string.h>

#include "asset_registry.h"

/* The bits of the exponent of a float. All bits set means infinity or not a number. */
#define FLOAT_EXPONENT_BITS 0x7f800000u

static const uint8_t magic[4] = {'7', 'D', 'F', 'P'};

static void put32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static uint32_t get32(const uint8_t *in)
{
    return (uint32_t)in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}

int wire_type(const uint8_t *packet, size_t length)
{
    if (length < 5 || memcmp(packet, magic, sizeof magic) != 0)
        return -1;
    return packet[4];
}

void wire_ring_write(uint8_t out[WIRE_RING_SIZE], const WireRing *ring)
{
    memcpy(out, magic, sizeof magic);
    out[4] = WIRE_TYPE_RING;
    out[5] = ring->api;
    out[6] = ring->flags;
    put32(out + 7, ring->number);
    memcpy(out + 11, ring->session, WIRE_SESSION_SIZE);
    out[19] = (uint8_t)ring->http_port;
    out[20] = (uint8_t)(ring->http_port >> 8);
}

int wire_ring_read(const uint8_t *packet, size_t length, WireRing *ring)
{
    /* A ring of a later api can be longer: the reader takes the first fields and skips the rest. */
    if (length < WIRE_RING_SIZE || wire_type(packet, length) != WIRE_TYPE_RING || packet[5] < 1)
        return 0;
    ring->api = packet[5];
    ring->flags = packet[6];
    ring->number = get32(packet + 7);
    memcpy(ring->session, packet + 11, WIRE_SESSION_SIZE);
    ring->http_port = (uint16_t)(packet[19] | packet[20] << 8);
    return 1;
}

void wire_answer_write(uint8_t out[WIRE_ANSWER_SIZE], const WireAnswer *answer)
{
    memcpy(out, magic, sizeof magic);
    out[4] = WIRE_TYPE_ANSWER;
    out[5] = answer->api;
    memcpy(out + 6, answer->client, 3);
    out[9] = answer->flags;
    put32(out + 10, answer->number);
    memcpy(out + 14, answer->session, WIRE_SESSION_SIZE);
}

int wire_answer_read(const uint8_t *packet, size_t length, WireAnswer *answer)
{
    if (length != WIRE_ANSWER_SIZE || wire_type(packet, length) != WIRE_TYPE_ANSWER || packet[5] < 1)
        return 0;
    answer->api = packet[5];
    memcpy(answer->client, packet + 6, 3);
    answer->flags = packet[9];
    answer->number = get32(packet + 10);
    memcpy(answer->session, packet + 14, WIRE_SESSION_SIZE);
    return 1;
}

/* ---- the game packets of slice S2 ---- */

static void put16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static uint16_t get16(const uint8_t *in)
{
    return (uint16_t)(in[0] | in[1] << 8);
}

/* The floats go as the bits of IEEE 754 single precision, little endian. */
static void put_float(uint8_t *out, float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof bits);
    put32(out, bits);
}

/* Read a float. Return 0 for infinity or not a number, so no later compare sees such a value. */
static int get_float(const uint8_t *in, float *value)
{
    uint32_t bits = get32(in);

    if ((bits & FLOAT_EXPONENT_BITS) == FLOAT_EXPONENT_BITS)
        return 0;
    memcpy(value, &bits, sizeof bits);
    return 1;
}

static int sound_ok(const WireSound *sound)
{
    int i;

    if (sound->sound < ASSET_SOUND_FIRST || sound->sound >= ASSET_SOUND_TABLE || sound->at_place > 1)
        return 0;
    if (!(sound->gain >= 0.0f && sound->gain <= WIRE_GAIN_MAX) || !(sound->pitch > 0.0f && sound->pitch <= WIRE_PITCH_MAX))
        return 0;
    for (i = 0; i < 3; i++) {
        if (!(sound->place[i] >= -WIRE_PLACE_MAX && sound->place[i] <= WIRE_PLACE_MAX))
            return 0;
        /* A sound at the listener has no place, so two writes of the same sound give the same bytes. */
        if (!sound->at_place && sound->place[i] != 0.0f)
            return 0;
    }
    return 1;
}

size_t wire_sound_write(uint8_t *out, size_t room, const WireSound *sound)
{
    size_t length = sound->at_place ? WIRE_SOUND_AT_SIZE : WIRE_SOUND_TO_SIZE;
    uint8_t *at = out + 7;
    int i;

    if (room < length || !sound_ok(sound))
        return 0;
    memcpy(out, magic, sizeof magic);
    out[4] = sound->at_place ? WIRE_TYPE_SOUND_AT : WIRE_TYPE_SOUND_TO;
    put16(out + 5, sound->sound);
    if (sound->at_place)
        for (i = 0; i < 3; i++, at += 4)
            put_float(at, sound->place[i]);
    put_float(at, sound->gain);
    put_float(at + 4, sound->pitch);
    return length;
}

int wire_sound_read(const uint8_t *packet, size_t length, WireSound *sound)
{
    int type = wire_type(packet, length), i;
    const uint8_t *at = packet + 7;
    WireSound read;

    memset(sound, 0, sizeof *sound);
    if (!(type == WIRE_TYPE_SOUND_AT && length == WIRE_SOUND_AT_SIZE) &&
        !(type == WIRE_TYPE_SOUND_TO && length == WIRE_SOUND_TO_SIZE))
        return 0;
    /* The struct is cleared first, so its padding bytes are 0 and two reads of one packet compare equal. */
    memset(&read, 0, sizeof read);
    read.at_place = type == WIRE_TYPE_SOUND_AT;
    read.sound = get16(packet + 5);
    if (read.at_place)
        for (i = 0; i < 3; i++, at += 4)
            if (!get_float(at, &read.place[i]))
                return 0;
    if (!get_float(at, &read.gain) || !get_float(at + 4, &read.pitch) || !sound_ok(&read))
        return 0;
    *sound = read;
    return 1;
}

/* The text is printable ASCII up to the first zero, and only zeros after it. The last byte is always 0. */
static int widget_text_ok(const char text[WIRE_WIDGET_TEXT_SIZE])
{
    int i, ended = 0;

    for (i = 0; i < WIRE_WIDGET_TEXT_SIZE; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c == 0)
            ended = 1;
        else if (ended || c < ' ' || c > '~')
            return 0;
    }
    return ended;
}

static int widget_ok(const WireWidget *widget)
{
    if (widget->kind >= WIRE_WIDGET_KIND_COUNT || widget->slot >= WIRE_WIDGET_SLOTS || !widget_text_ok(widget->text))
        return 0;
    if (widget->kind == WIRE_WIDGET_CLEAR)
        return widget->tenths == 0 && widget->value == 0 && widget->text[0] == 0;
    if (widget->tenths < 1 || widget->tenths > WIRE_WIDGET_TENTHS_MAX)
        return 0;
    if (widget->kind == WIRE_WIDGET_MESSAGE)
        return widget->value == 0;
    if (widget->kind == WIRE_WIDGET_BAR)
        return widget->value <= WIRE_WIDGET_BAR_MAX;
    return widget->value >= ASSET_TEXTURE_FIRST && widget->value < ASSET_TEXTURE_END;
}

size_t wire_widget_write(uint8_t *out, size_t room, const WireWidget *widget)
{
    if (room < WIRE_WIDGET_SIZE || !widget_ok(widget))
        return 0;
    memcpy(out, magic, sizeof magic);
    out[4] = WIRE_TYPE_WIDGET;
    out[5] = widget->kind;
    out[6] = widget->slot;
    put16(out + 7, widget->tenths);
    put16(out + 9, widget->value);
    memcpy(out + 11, widget->text, WIRE_WIDGET_TEXT_SIZE);
    return WIRE_WIDGET_SIZE;
}

int wire_widget_read(const uint8_t *packet, size_t length, WireWidget *widget)
{
    WireWidget read;

    memset(widget, 0, sizeof *widget);
    if (length != WIRE_WIDGET_SIZE || wire_type(packet, length) != WIRE_TYPE_WIDGET)
        return 0;
    memset(&read, 0, sizeof read);
    read.kind = packet[5];
    read.slot = packet[6];
    read.tenths = get16(packet + 7);
    read.value = get16(packet + 9);
    memcpy(read.text, packet + 11, WIRE_WIDGET_TEXT_SIZE);
    if (!widget_ok(&read))
        return 0;
    *widget = read;
    return 1;
}
