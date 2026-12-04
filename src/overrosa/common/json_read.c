/* The pieces of a strict JSON reader. See json_read.h. */
#include "json_read.h"

#include <string.h>

void json_skip_space(JsonParser *p)
{
    while (p->at < p->end && (*p->at == ' ' || *p->at == '\t' || *p->at == '\n' || *p->at == '\r'))
        p->at++;
}

int json_expect(JsonParser *p, char c)
{
    json_skip_space(p);
    if (p->at >= p->end || *p->at != c)
        return FAIL(p, OFFER_ERR_SYNTAX);
    p->at++;
    return 1;
}

int json_peek(JsonParser *p, char c)
{
    json_skip_space(p);
    return p->at < p->end && *p->at == c;
}

/* Say if the bytes are valid UTF-8 (no overlong forms, no surrogates, nothing above U+10FFFF). */
static int utf8_ok(const unsigned char *s)
{
    while (*s) {
        unsigned c = *s;
        unsigned need = 0, min = 0, value = 0;

        if (c < 0x80) {
            s++;
            continue;
        }
        if (c >= 0xc2 && c <= 0xdf) { need = 1; min = 0x80; value = c & 0x1f; }
        else if (c >= 0xe0 && c <= 0xef) { need = 2; min = 0x800; value = c & 0x0f; }
        else if (c >= 0xf0 && c <= 0xf4) { need = 3; min = 0x10000; value = c & 0x07; }
        else return 0;
        s++;
        while (need--) {
            if ((*s & 0xc0) != 0x80)
                return 0;
            value = (value << 6) | (*s & 0x3f);
            s++;
        }
        if (value < min || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
            return 0;
    }
    return 1;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Read a JSON string into out (at most cap - 1 bytes, then a 0). A longer string, a control
 * character, an unknown escape and a bad UTF-8 text refuse the offer. A \u escape for a surrogate
 * is refused. When out is NULL the string is only skipped. */
int json_string(JsonParser *p, char *out, size_t cap)
{
    size_t length = 0;

    if (!json_expect(p, '"'))
        return 0;
    for (;;) {
        unsigned char c;
        unsigned value = 0;

        if (p->at >= p->end)
            return FAIL(p, OFFER_ERR_SYNTAX);
        c = (unsigned char)*p->at++;
        if (c == '"')
            break;
        if (c < 0x20)
            return FAIL(p, OFFER_ERR_SYNTAX);
        if (c == '\\') {
            if (p->at >= p->end)
                return FAIL(p, OFFER_ERR_SYNTAX);
            c = (unsigned char)*p->at++;
            if (c == '"' || c == '\\' || c == '/')
                value = c;
            else if (c == 'n') value = '\n';
            else if (c == 't') value = '\t';
            else if (c == 'r') value = '\r';
            else if (c == 'b') value = '\b';
            else if (c == 'f') value = '\f';
            else if (c == 'u') {
                int i;

                if (p->end - p->at < 4)
                    return FAIL(p, OFFER_ERR_SYNTAX);
                for (i = 0; i < 4; i++) {
                    int digit = hex_value(p->at[i]);

                    if (digit < 0)
                        return FAIL(p, OFFER_ERR_SYNTAX);
                    value = value * 16 + (unsigned)digit;
                }
                p->at += 4;
                if (value >= 0xd800 && value <= 0xdfff)
                    return FAIL(p, OFFER_ERR_SYNTAX);
            } else
                return FAIL(p, OFFER_ERR_SYNTAX);
            if (value == 0)
                return FAIL(p, OFFER_ERR_SYNTAX);
            if (out != NULL) {
                /* Write the value as UTF-8. */
                unsigned char bytes[4];
                size_t n, k;

                if (value < 0x80) { bytes[0] = (unsigned char)value; n = 1; }
                else if (value < 0x800) { bytes[0] = (unsigned char)(0xc0 | value >> 6); bytes[1] = (unsigned char)(0x80 | (value & 0x3f)); n = 2; }
                else { bytes[0] = (unsigned char)(0xe0 | value >> 12); bytes[1] = (unsigned char)(0x80 | ((value >> 6) & 0x3f)); bytes[2] = (unsigned char)(0x80 | (value & 0x3f)); n = 3; }
                if (length + n >= cap)
                    return FAIL(p, OFFER_ERR_FIELD);
                for (k = 0; k < n; k++)
                    out[length++] = (char)bytes[k];
            }
            continue;
        }
        if (out != NULL) {
            if (length + 1 >= cap)
                return FAIL(p, OFFER_ERR_FIELD);
            out[length++] = (char)c;
        }
    }
    if (out != NULL) {
        out[length] = 0;
        if (!utf8_ok((const unsigned char *)out))
            return FAIL(p, OFFER_ERR_SYNTAX);
    }
    return 1;
}

/* A whole number with no sign, fraction or exponent, at most max. */
int json_uint(JsonParser *p, uint64_t *out, uint64_t max)
{
    uint64_t value = 0;
    int digits = 0;

    json_skip_space(p);
    if (p->at >= p->end || *p->at < '0' || *p->at > '9')
        return FAIL(p, OFFER_ERR_FIELD);
    if (*p->at == '0' && p->at + 1 < p->end && p->at[1] >= '0' && p->at[1] <= '9')
        return FAIL(p, OFFER_ERR_SYNTAX);
    while (p->at < p->end && *p->at >= '0' && *p->at <= '9') {
        if (++digits > 19)
            return FAIL(p, OFFER_ERR_LIMIT);
        value = value * 10 + (uint64_t)(*p->at - '0');
        p->at++;
    }
    if (p->at < p->end && (*p->at == '.' || *p->at == 'e' || *p->at == 'E'))
        return FAIL(p, OFFER_ERR_FIELD);
    if (value > max)
        return FAIL(p, OFFER_ERR_LIMIT);
    *out = value;
    return 1;
}

int json_bool(JsonParser *p, int *out)
{
    json_skip_space(p);
    if (p->end - p->at >= 4 && memcmp(p->at, "true", 4) == 0) {
        p->at += 4;
        *out = 1;
        return 1;
    }
    if (p->end - p->at >= 5 && memcmp(p->at, "false", 5) == 0) {
        p->at += 5;
        *out = 0;
        return 1;
    }
    return FAIL(p, OFFER_ERR_FIELD);
}


/* Skip an array or an object, with the depth limit. */
static int skip_container(JsonParser *p, char open, char close)
{
    int first = 1;

    if (++p->depth > OFFER_MAX_DEPTH)
        return FAIL(p, OFFER_ERR_DEPTH);
    if (!json_expect(p, open))
        return 0;
    for (;;) {
        if (json_peek(p, close)) {
            p->at++;
            break;
        }
        if (!first && !json_expect(p, ','))
            return 0;
        first = 0;
        if (open == '{') {
            if (!json_string(p, NULL, 0) || !json_expect(p, ':'))
                return 0;
        }
        if (!json_skip(p))
            return 0;
    }
    p->depth--;
    return 1;
}

/* Skip any JSON value. */
int json_skip(JsonParser *p)
{
    json_skip_space(p);
    if (p->at >= p->end)
        return FAIL(p, OFFER_ERR_SYNTAX);
    if (*p->at == '"')
        return json_string(p, NULL, 0);
    if (*p->at == '{')
        return skip_container(p, '{', '}');
    if (*p->at == '[')
        return skip_container(p, '[', ']');
    if (p->end - p->at >= 4 && memcmp(p->at, "true", 4) == 0) { p->at += 4; return 1; }
    if (p->end - p->at >= 5 && memcmp(p->at, "false", 5) == 0) { p->at += 5; return 1; }
    if (p->end - p->at >= 4 && memcmp(p->at, "null", 4) == 0) { p->at += 4; return 1; }
    if (*p->at == '-' || (*p->at >= '0' && *p->at <= '9')) {
        int digits = 0;

        if (*p->at == '-')
            p->at++;
        while (p->at < p->end && ((*p->at >= '0' && *p->at <= '9') || *p->at == '.' || *p->at == 'e' ||
                                  *p->at == 'E' || *p->at == '+' || *p->at == '-')) {
            if (++digits > 40)
                return FAIL(p, OFFER_ERR_SYNTAX);
            p->at++;
        }
        return digits > 0 ? 1 : FAIL(p, OFFER_ERR_SYNTAX);
    }
    return FAIL(p, OFFER_ERR_SYNTAX);
}
