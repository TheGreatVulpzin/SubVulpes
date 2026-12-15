/* The offer request of a client (POST /overrosa/v1/offer): what the client can load and accept. The
 * host reads it from a client, so the reader trusts nothing. It has a limit on the length, on the
 * depth and on each text, and refuses the request for the first mistake. See docs/protocol.md. */
#ifndef SR_HOST_REQUEST_H
#define SR_HOST_REQUEST_H

#include <stddef.h>
#include <stdint.h>

#include "offer.h"

#define HOST_REQUEST_MAX_BYTES (16 * 1024)

/* The file kinds that a client can load, as bits. */
enum {
    HOST_KIND_PNG = 1,
    HOST_KIND_WAV = 2,
    HOST_KIND_CSM = 4,
    HOST_KIND_SBC = 8,
    HOST_KIND_SBB = 16,
    HOST_KIND_SBL = 32,
    HOST_KIND_INI = 64, /* the records of item types (slice S3) */
    HOST_KIND_DDS = 128 /* a compressed picture: DXT1 or DXT5 */
};

typedef struct HostRequest {
    int api;
    char client[33];
    OfferLimits limits;
    uint32_t texture_pixels;
    uint32_t sound_seconds;
    int kinds;
    int maps;
} HostRequest;

/* Read a request. The keys api and limits (with file, mod and total) are required. "kinds" and
 * "maps" default to nothing. Keys that the reader does not know are skipped. Return OFFER_ERR_NONE or
 * the first rule that the text breaks. */
OfferError host_request_parse(const char *json, size_t length, HostRequest *out);

/* The kind bit of a game path (by its extension), or 0. */
int host_kind_of_path(const char *path);

#endif /* SR_HOST_REQUEST_H */
