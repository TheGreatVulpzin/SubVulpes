/* The head of an HTTP request that a client sends to the host: the request line and the headers. The host
 * reads it from a client, so the reader trusts nothing. It keeps only what the module needs: the method,
 * the path, the session and the length of the body. It refuses a head with a header that it does not
 * handle safely. See docs/protocol.md. */
#ifndef SR_HOST_HEAD_H
#define SR_HOST_HEAD_H

#include <stddef.h>

#define HOST_HEAD_MORE (-1)

typedef struct HostHead {
    char method[8];
    char path[256];
    char session[40];
    /* The value of Content-Length, or 0 when the head has none. */
    size_t content_length;
    /* 1 when the client wants the connection closed after the answer (Connection: close, or HTTP/1.0). */
    int close;
    /* The bytes of the head, with the empty line. The body starts here. */
    size_t head_size;
} HostHead;

/* Read the head from "text", which holds "length" bytes that the caller got so far and ends with a zero
 * byte. The reader writes zero bytes into the text. "max_body" is the biggest body that it accepts.
 * Return 0 for a good head, HOST_HEAD_MORE when the empty line has not come yet, or the HTTP status that
 * the caller must send (400, 413). The bytes after the head must not be longer than the body. */
int host_head_parse(char *text, size_t length, size_t max_body, HostHead *out);

#endif /* SR_HOST_HEAD_H */
