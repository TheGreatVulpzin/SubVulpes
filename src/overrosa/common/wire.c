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
static int text_ok(const char *text, int size)
{
    int i, ended = 0;

    for (i = 0; i < size; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c == 0)
            ended = 1;
        else if (ended || c < ' ' || c > '~')
            return 0;
    }
    return ended;
}

static int widget_text_ok(const char text[WIRE_WIDGET_TEXT_SIZE])
{
    return text_ok(text, WIRE_WIDGET_TEXT_SIZE);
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

/* ---- the scene packets of slice S2b ---- */

/* Read "count" floats. Return 0 when one is infinity or not a number. */
static int get_floats(const uint8_t *in, float *out, int count)
{
    int i;

    for (i = 0; i < count; i++)
        if (!get_float(in + 4 * i, &out[i]))
            return 0;
    return 1;
}

static void put_floats(uint8_t *out, const float *in, int count)
{
    int i;

    for (i = 0; i < count; i++)
        put_float(out + 4 * i, in[i]);
}

/* Every part is from -limit to limit. The test is written so that a not a number fails it. */
static int floats_within(const float *values, int count, float limit)
{
    int i;

    for (i = 0; i < count; i++)
        if (!(values[i] >= -limit && values[i] <= limit))
            return 0;
    return 1;
}

static int floats_zero(const float *values, int count)
{
    int i;

    for (i = 0; i < count; i++)
        if (values[i] != 0.0f)
            return 0;
    return 1;
}

static int bytes_zero(const uint8_t *values, int count)
{
    int i;

    for (i = 0; i < count; i++)
        if (values[i] != 0)
            return 0;
    return 1;
}

static void put_header(uint8_t *out, uint8_t type)
{
    memcpy(out, magic, sizeof magic);
    out[4] = type;
}

/* Say if the packet has the type and the exact length. */
static int packet_is(const uint8_t *packet, size_t length, uint8_t type, size_t size)
{
    return length == size && wire_type(packet, length) == type;
}

/* effect: kind (1), count (1), texture (2), scale (4), place (12), dir (12) */

static int effect_ok(const WireEffect *effect)
{
    int texture_ok = effect->texture == 0 || (effect->texture >= ASSET_TEXTURE_FIRST && effect->texture < ASSET_TEXTURE_END);

    return texture_ok && effect->kind < WIRE_EFFECT_KIND_COUNT && effect->count >= 1 && effect->count <= WIRE_EFFECT_COUNT_MAX &&
           effect->scale >= WIRE_EFFECT_SCALE_MIN && effect->scale <= WIRE_EFFECT_SCALE_MAX &&
           floats_within(effect->place, 3, WIRE_PLACE_MAX) && floats_within(effect->dir, 3, 1.0f);
}

size_t wire_effect_write(uint8_t *out, size_t room, const WireEffect *effect)
{
    if (room < WIRE_EFFECT_SIZE || !effect_ok(effect))
        return 0;
    put_header(out, WIRE_TYPE_EFFECT);
    out[5] = effect->kind;
    out[6] = effect->count;
    put16(out + 7, effect->texture);
    put_float(out + 9, effect->scale);
    put_floats(out + 13, effect->place, 3);
    put_floats(out + 25, effect->dir, 3);
    return WIRE_EFFECT_SIZE;
}

int wire_effect_read(const uint8_t *packet, size_t length, WireEffect *effect)
{
    WireEffect read;

    memset(effect, 0, sizeof *effect);
    if (!packet_is(packet, length, WIRE_TYPE_EFFECT, WIRE_EFFECT_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.kind = packet[5];
    read.count = packet[6];
    read.texture = get16(packet + 7);
    if (!get_float(packet + 9, &read.scale) || !get_floats(packet + 13, read.place, 3) ||
        !get_floats(packet + 25, read.dir, 3) || !effect_ok(&read))
        return 0;
    *effect = read;
    return 1;
}

/* look: entity (1), index (2), model (2), texture (2) */

static int look_ok(const WireLook *look)
{
    int model_ok = look->model == 0 || (look->model >= ASSET_MODEL_FIRST && look->model < ASSET_MODEL_TABLE);
    int texture_ok = look->texture == 0 || (look->texture >= ASSET_TEXTURE_FIRST && look->texture < ASSET_TEXTURE_END);

    /* The model of a human is built from its skeleton, so a human gets a texture only. */
    if (look->entity == WIRE_LOOK_HUMAN && look->model != 0)
        return 0;
    return look->entity >= WIRE_LOOK_HUMAN && look->entity < WIRE_LOOK_ENTITY_COUNT && look->index < WIRE_LOOK_INDEX_MAX &&
           model_ok && texture_ok;
}

size_t wire_look_write(uint8_t *out, size_t room, const WireLook *look)
{
    if (room < WIRE_LOOK_SIZE || !look_ok(look))
        return 0;
    put_header(out, WIRE_TYPE_LOOK);
    out[5] = look->entity;
    put16(out + 6, look->index);
    put16(out + 8, look->model);
    put16(out + 10, look->texture);
    return WIRE_LOOK_SIZE;
}

int wire_look_read(const uint8_t *packet, size_t length, WireLook *look)
{
    WireLook read;

    memset(look, 0, sizeof *look);
    if (!packet_is(packet, length, WIRE_TYPE_LOOK, WIRE_LOOK_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.entity = packet[5];
    read.index = get16(packet + 6);
    read.model = get16(packet + 8);
    read.texture = get16(packet + 10);
    if (!look_ok(&read))
        return 0;
    *look = read;
    return 1;
}

/* camera: kind (1), strength (4), tenths (2), color (3), pos (12), target (12) */

static int camera_ok(const WireCamera *camera)
{
    int has_color = camera->kind == WIRE_CAMERA_FADE;
    int has_pos = camera->kind == WIRE_CAMERA_HOLD;

    if (camera->kind >= WIRE_CAMERA_KIND_COUNT)
        return 0;
    if (camera->kind == WIRE_CAMERA_CLEAR)
        return camera->strength == 0.0f && camera->tenths == 0 && bytes_zero(camera->color, 3) &&
               floats_zero(camera->pos, 3) && floats_zero(camera->target, 3);
    if (camera->tenths < 1 || camera->tenths > WIRE_CAMERA_TENTHS_MAX)
        return 0;
    /* A field that the kind does not use stays 0, so two writers give the same bytes for the same effect. */
    if ((!has_color && !bytes_zero(camera->color, 3)) ||
        (!has_pos && (!floats_zero(camera->pos, 3) || !floats_zero(camera->target, 3))))
        return 0;
    if (has_pos)
        return camera->strength == 0.0f && floats_within(camera->pos, 3, WIRE_PLACE_MAX) &&
               floats_within(camera->target, 3, WIRE_PLACE_MAX);
    return camera->strength > 0.0f && camera->strength <= 1.0f;
}

size_t wire_camera_write(uint8_t *out, size_t room, const WireCamera *camera)
{
    if (room < WIRE_CAMERA_SIZE || !camera_ok(camera))
        return 0;
    put_header(out, WIRE_TYPE_CAMERA);
    out[5] = camera->kind;
    put_float(out + 6, camera->strength);
    put16(out + 10, camera->tenths);
    memcpy(out + 12, camera->color, 3);
    put_floats(out + 15, camera->pos, 3);
    put_floats(out + 27, camera->target, 3);
    return WIRE_CAMERA_SIZE;
}

int wire_camera_read(const uint8_t *packet, size_t length, WireCamera *camera)
{
    WireCamera read;

    memset(camera, 0, sizeof *camera);
    if (!packet_is(packet, length, WIRE_TYPE_CAMERA, WIRE_CAMERA_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.kind = packet[5];
    read.tenths = get16(packet + 10);
    memcpy(read.color, packet + 12, 3);
    if (!get_float(packet + 6, &read.strength) || !get_floats(packet + 15, read.pos, 3) ||
        !get_floats(packet + 27, read.target, 3) || !camera_ok(&read))
        return 0;
    *camera = read;
    return 1;
}

/* tint: rgba (4), tenths (2) */

static int tint_ok(const WireTint *tint)
{
    if (bytes_zero(tint->rgba, 4))
        return tint->tenths == 0;
    return tint->rgba[3] >= 1 && tint->rgba[3] <= WIRE_TINT_ALPHA_MAX && tint->tenths >= 1 &&
           tint->tenths <= WIRE_SCENE_TENTHS_MAX;
}

size_t wire_tint_write(uint8_t *out, size_t room, const WireTint *tint)
{
    if (room < WIRE_TINT_SIZE || !tint_ok(tint))
        return 0;
    put_header(out, WIRE_TYPE_TINT);
    memcpy(out + 5, tint->rgba, 4);
    put16(out + 9, tint->tenths);
    return WIRE_TINT_SIZE;
}

int wire_tint_read(const uint8_t *packet, size_t length, WireTint *tint)
{
    WireTint read;

    memset(tint, 0, sizeof *tint);
    if (!packet_is(packet, length, WIRE_TYPE_TINT, WIRE_TINT_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    memcpy(read.rgba, packet + 5, 4);
    read.tenths = get16(packet + 9);
    if (!tint_ok(&read))
        return 0;
    *tint = read;
    return 1;
}

/* sky: kind (1), value (4), color (3), tenths (2) */

static int sky_ok(const WireSky *sky)
{
    if (sky->kind >= WIRE_SKY_KIND_COUNT)
        return 0;
    if (sky->kind == WIRE_SKY_CLEAR)
        return sky->value == 0.0f && bytes_zero(sky->color, 3) && sky->tenths == 0;
    if (sky->tenths < 1 || sky->tenths > WIRE_SCENE_TENTHS_MAX)
        return 0;
    if (sky->kind == WIRE_SKY_FOG)
        return sky->value >= WIRE_FOG_MIN && sky->value <= WIRE_FOG_MAX;
    if (sky->kind == WIRE_SKY_COLOR)
        return sky->value == 0.0f;
    return sky->value >= 0.0f && sky->value < WIRE_HOURS_PER_DAY && bytes_zero(sky->color, 3);
}

size_t wire_sky_write(uint8_t *out, size_t room, const WireSky *sky)
{
    if (room < WIRE_SKY_SIZE || !sky_ok(sky))
        return 0;
    put_header(out, WIRE_TYPE_SKY);
    out[5] = sky->kind;
    put_float(out + 6, sky->value);
    memcpy(out + 10, sky->color, 3);
    put16(out + 13, sky->tenths);
    return WIRE_SKY_SIZE;
}

int wire_sky_read(const uint8_t *packet, size_t length, WireSky *sky)
{
    WireSky read;

    memset(sky, 0, sizeof *sky);
    if (!packet_is(packet, length, WIRE_TYPE_SKY, WIRE_SKY_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.kind = packet[5];
    memcpy(read.color, packet + 10, 3);
    read.tenths = get16(packet + 13);
    if (!get_float(packet + 6, &read.value) || !sky_ok(&read))
        return 0;
    *sky = read;
    return 1;
}

/* marker: kind (1), slot (1), tenths (2), place (12), color (3), text (16) */

static int marker_ok(const WireMarker *marker)
{
    if (marker->kind >= WIRE_MARKER_KIND_COUNT || marker->slot >= WIRE_MARKER_SLOTS ||
        !text_ok(marker->text, WIRE_MARKER_TEXT_SIZE))
        return 0;
    if (marker->kind == WIRE_MARKER_CLEAR)
        return marker->tenths == 0 && floats_zero(marker->place, 3) && bytes_zero(marker->color, 3) &&
               marker->text[0] == 0;
    return marker->tenths >= 1 && marker->tenths <= WIRE_SCENE_TENTHS_MAX && floats_within(marker->place, 3, WIRE_PLACE_MAX);
}

size_t wire_marker_write(uint8_t *out, size_t room, const WireMarker *marker)
{
    if (room < WIRE_MARKER_SIZE || !marker_ok(marker))
        return 0;
    put_header(out, WIRE_TYPE_MARKER);
    out[5] = marker->kind;
    out[6] = marker->slot;
    put16(out + 7, marker->tenths);
    put_floats(out + 9, marker->place, 3);
    memcpy(out + 21, marker->color, 3);
    memcpy(out + 24, marker->text, WIRE_MARKER_TEXT_SIZE);
    return WIRE_MARKER_SIZE;
}

int wire_marker_read(const uint8_t *packet, size_t length, WireMarker *marker)
{
    WireMarker read;

    memset(marker, 0, sizeof *marker);
    if (!packet_is(packet, length, WIRE_TYPE_MARKER, WIRE_MARKER_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.kind = packet[5];
    read.slot = packet[6];
    read.tenths = get16(packet + 7);
    memcpy(read.color, packet + 21, 3);
    memcpy(read.text, packet + 24, WIRE_MARKER_TEXT_SIZE);
    if (!get_floats(packet + 9, read.place, 3) || !marker_ok(&read))
        return 0;
    *marker = read;
    return 1;
}

/* style: font (1), size (1), flags (2), alpha (1), box_alpha (1) */
#define WIRE_STYLE_BYTES 6

static int style_ok(const WireStyle *style)
{
    int has_box = (style->flags & WIRE_STYLE_BOX) != 0;
    int align = (style->flags >> WIRE_STYLE_ALIGN_SHIFT) & 3;

    return style->font < WIRE_STYLE_FONTS && style->size >= WIRE_STYLE_SIZE_MIN && style->size <= WIRE_STYLE_SIZE_MAX &&
           (style->flags & ~WIRE_STYLE_ALL) == 0 && align < 3 && style->alpha >= 1 &&
           (has_box ? style->box_alpha >= 1 : style->box_alpha == 0);
}

static void put_style(uint8_t *out, const WireStyle *style)
{
    out[0] = style->font;
    out[1] = style->size;
    put16(out + 2, style->flags);
    out[4] = style->alpha;
    out[5] = style->box_alpha;
}

static void get_style(const uint8_t *in, WireStyle *style)
{
    style->font = in[0];
    style->size = in[1];
    style->flags = get16(in + 2);
    style->alpha = in[4];
    style->box_alpha = in[5];
}

/* tag: kind (1), slot (2), index (2), tenths (2), place (12), color (3), style (6), near, far, cone, fade, hidden (5),
 * text (32) */

static int tag_ok(const WireTag *tag)
{
    int by_entity = tag->kind >= WIRE_TAG_HUMAN && tag->kind <= WIRE_TAG_OBJECT;

    if (tag->kind >= WIRE_TAG_KIND_COUNT || tag->slot >= WIRE_TAG_SLOTS || !text_ok(tag->text, WIRE_TAG_TEXT_SIZE))
        return 0;
    if (tag->kind == WIRE_TAG_CLEAR) {
        WireStyle none;

        memset(&none, 0, sizeof none);
        return tag->index == 0 && tag->tenths == 0 && floats_zero(tag->place, 3) && bytes_zero(tag->color, 3) &&
               memcmp(&tag->style, &none, sizeof none) == 0 && tag->near_units == 0 && tag->far_units == 0 &&
               tag->cone == 0 && tag->fade == 0 && tag->hidden == 0 && tag->text[0] == 0;
    }
    if (tag->tenths < 1 || tag->tenths > WIRE_SCENE_TENTHS_MAX || tag->text[0] == 0 || !style_ok(&tag->style) ||
        tag->cone > WIRE_TAG_CONE_MAX || tag->fade > WIRE_TAG_FADE_MAX || tag->hidden > 1)
        return 0;
    /* A tag has no screen place, so no align bits. The distance range must have room. */
    if ((tag->style.flags >> WIRE_STYLE_ALIGN_SHIFT) != 0 ||
        (tag->far_units != 0 && (unsigned)tag->near_units >= (unsigned)tag->far_units * 2u))
        return 0;
    /* An entity tag has no place, and a place tag has no entity. */
    if (by_entity)
        return tag->index < WIRE_LOOK_INDEX_MAX && floats_zero(tag->place, 3);
    return tag->index == 0 && floats_within(tag->place, 3, WIRE_PLACE_MAX);
}

size_t wire_tag_write(uint8_t *out, size_t room, const WireTag *tag)
{
    if (room < WIRE_TAG_SIZE || !tag_ok(tag))
        return 0;
    put_header(out, WIRE_TYPE_TAG);
    out[5] = tag->kind;
    put16(out + 6, tag->slot);
    put16(out + 8, tag->index);
    put16(out + 10, tag->tenths);
    put_floats(out + 12, tag->place, 3);
    memcpy(out + 24, tag->color, 3);
    put_style(out + 27, &tag->style);
    out[33] = tag->near_units;
    out[34] = tag->far_units;
    out[35] = tag->cone;
    out[36] = tag->fade;
    out[37] = tag->hidden;
    memcpy(out + 38, tag->text, WIRE_TAG_TEXT_SIZE);
    return WIRE_TAG_SIZE;
}

int wire_tag_read(const uint8_t *packet, size_t length, WireTag *tag)
{
    WireTag read;

    memset(tag, 0, sizeof *tag);
    if (!packet_is(packet, length, WIRE_TYPE_TAG, WIRE_TAG_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.kind = packet[5];
    read.slot = get16(packet + 6);
    read.index = get16(packet + 8);
    read.tenths = get16(packet + 10);
    memcpy(read.color, packet + 24, 3);
    get_style(packet + 27, &read.style);
    read.near_units = packet[33];
    read.far_units = packet[34];
    read.cone = packet[35];
    read.fade = packet[36];
    read.hidden = packet[37];
    memcpy(read.text, packet + 38, WIRE_TAG_TEXT_SIZE);
    if (!get_floats(packet + 12, read.place, 3) || !tag_ok(&read))
        return 0;
    *tag = read;
    return 1;
}

/* tag show: first (2), count (2), hidden (1) */

static int tag_show_ok(const WireTagShow *show)
{
    return show->count >= 1 && show->count <= WIRE_TAG_SLOTS && show->first < WIRE_TAG_SLOTS &&
           (unsigned)show->first + show->count <= WIRE_TAG_SLOTS && show->hidden <= 1;
}

size_t wire_tag_show_write(uint8_t *out, size_t room, const WireTagShow *show)
{
    if (room < WIRE_TAG_SHOW_SIZE || !tag_show_ok(show))
        return 0;
    put_header(out, WIRE_TYPE_TAG_SHOW);
    put16(out + 5, show->first);
    put16(out + 7, show->count);
    out[9] = show->hidden;
    return WIRE_TAG_SHOW_SIZE;
}

int wire_tag_show_read(const uint8_t *packet, size_t length, WireTagShow *show)
{
    WireTagShow read;

    memset(show, 0, sizeof *show);
    if (!packet_is(packet, length, WIRE_TYPE_TAG_SHOW, WIRE_TAG_SHOW_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.first = get16(packet + 5);
    read.count = get16(packet + 7);
    read.hidden = packet[9];
    if (!tag_show_ok(&read))
        return 0;
    *show = read;
    return 1;
}

/* text: kind (1), tenths (2), color (3), style (6), text (96) */

static int text_message_ok(const WireText *message)
{
    WireStyle none;

    if (message->kind >= WIRE_TEXT_KIND_COUNT || !text_ok(message->text, WIRE_TEXT_TEXT_SIZE))
        return 0;
    if (message->kind == WIRE_TEXT_CLEAR) {
        memset(&none, 0, sizeof none);
        return message->tenths == 0 && bytes_zero(message->color, 3) && memcmp(&message->style, &none, sizeof none) == 0 &&
               message->text[0] == 0;
    }
    return message->tenths >= 1 && message->tenths <= WIRE_TEXT_TENTHS_MAX && message->text[0] != 0 &&
           style_ok(&message->style);
}

size_t wire_text_write(uint8_t *out, size_t room, const WireText *message)
{
    if (room < WIRE_TEXT_SIZE || !text_message_ok(message))
        return 0;
    put_header(out, WIRE_TYPE_TEXT);
    out[5] = message->kind;
    put16(out + 6, message->tenths);
    memcpy(out + 8, message->color, 3);
    put_style(out + 11, &message->style);
    memcpy(out + 17, message->text, WIRE_TEXT_TEXT_SIZE);
    return WIRE_TEXT_SIZE;
}

int wire_text_read(const uint8_t *packet, size_t length, WireText *message)
{
    WireText read;

    memset(message, 0, sizeof *message);
    if (!packet_is(packet, length, WIRE_TYPE_TEXT, WIRE_TEXT_SIZE))
        return 0;
    memset(&read, 0, sizeof read);
    read.kind = packet[5];
    read.tenths = get16(packet + 6);
    memcpy(read.color, packet + 8, 3);
    get_style(packet + 11, &read.style);
    memcpy(read.text, packet + 17, WIRE_TEXT_TEXT_SIZE);
    if (!text_message_ok(&read))
        return 0;
    *message = read;
    return 1;
}
