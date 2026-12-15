/* The pieces of a strict JSON reader. The reader of an offer (offer.c) and the reader of an offer
 * request (host_request.c) build on them. Each piece reads from a text with a known end, never
 * reads past the end, and sets the first error in the parser. The depth limit is OFFER_MAX_DEPTH. */
#ifndef SR_JSON_READ_H
#define SR_JSON_READ_H

#include <stddef.h>
#include <stdint.h>

#include "offer.h"

typedef struct JsonParser {
    const char *at;
    const char *end;
    int depth;
    OfferError error;
} JsonParser;

/* Set an error (the first one stays) and return 0. */
#define FAIL(parser, code) ((parser)->error = (parser)->error ? (parser)->error : (code), 0)

void json_skip_space(JsonParser *p);

/* Read one character after the spaces. Return 0 and set a syntax error when it is another one. */
int json_expect(JsonParser *p, char c);

/* Say if the next character after the spaces is "c". Nothing is read. */
int json_peek(JsonParser *p, char c);

/* Read a JSON string into out (at most cap - 1 bytes, then a 0). A longer string, a control
 * character, an unknown escape and a bad UTF-8 text are errors. A \u escape for a surrogate is an
 * error. When out is NULL the string is only skipped. */
int json_string(JsonParser *p, char *out, size_t cap);

/* A whole number with no sign, fraction or exponent, at most max. */
int json_uint(JsonParser *p, uint64_t *out, uint64_t max);

int json_bool(JsonParser *p, int *out);

/* Skip any JSON value, with the depth limit. */
int json_skip(JsonParser *p);

#endif /* SR_JSON_READ_H */
