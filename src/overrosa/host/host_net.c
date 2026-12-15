#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>

#include "host_net.h"
#include "host_head.h"

#define HEAD_MAX 8192
#define PEER_TIMEOUT_MS 5000u
/* A connection serves up to this many requests, and waits this long for the next one. An idle connection holds a
 * place of the pool, so the wait is short. */
#define KEEPALIVE_REQUESTS 1000
#define KEEPALIVE_IDLE_MS 5000u
#define SEND_TIMEOUT_MS 120000u

/* ---- the disk ---- */

static void fs_list(void *context, const char *folder, void (*visit)(void *, const char *, int), void *user)
{
    char pattern[MAX_PATH + 4];
    WIN32_FIND_DATAA data;
    HANDLE find;

    (void)context;
    if (snprintf(pattern, sizeof pattern, "%s\\*", folder) >= (int)sizeof pattern)
        return;
    find = FindFirstFileA(pattern, &data);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do {
        if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0)
            continue;
        /* A link can lead out of the mod folder, so the module never sees it. */
        if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        visit(user, data.cFileName, (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
    } while (FindNextFileA(find, &data));
    FindClose(find);
}

static unsigned char *fs_read(void *context, const char *path, size_t max, size_t *size)
{
    FILE *file = fopen(path, "rb");
    long length;
    unsigned char *data;

    (void)context;
    if (file == NULL)
        return NULL;
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 0 || (size_t)length > max ||
        fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = malloc((size_t)length + 1);
    if (data == NULL || fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    *size = (size_t)length;
    return data;
}

const HostFs host_net_fs = {NULL, fs_list, fs_read};

/* ---- the signature of a folder ---- */

#define SIGNATURE_DEPTH 8
#define SIGNATURE_ENTRIES 20000

static uint64_t mix(uint64_t hash, const void *data, size_t count)
{
    const unsigned char *bytes = data;
    size_t i;

    for (i = 0; i < count; i++)
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    return hash;
}

static uint64_t mix_data(uint64_t hash, const char *name, const WIN32_FIND_DATAA *data)
{
    hash = mix(hash, name, strlen(name) + 1);
    hash = mix(hash, &data->dwFileAttributes, sizeof data->dwFileAttributes);
    hash = mix(hash, &data->nFileSizeHigh, sizeof data->nFileSizeHigh);
    hash = mix(hash, &data->nFileSizeLow, sizeof data->nFileSizeLow);
    return mix(hash, &data->ftLastWriteTime, sizeof data->ftLastWriteTime);
}

static uint64_t walk(uint64_t hash, const char *folder, int depth, int *entries)
{
    char pattern[MAX_PATH + 4], child[MAX_PATH];
    WIN32_FIND_DATAA data;
    HANDLE find;

    if (snprintf(pattern, sizeof pattern, "%s\\*", folder) >= (int)sizeof pattern)
        return hash;
    find = FindFirstFileA(pattern, &data);
    if (find == INVALID_HANDLE_VALUE)
        return hash;
    do {
        if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0)
            continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        if (++*entries > SIGNATURE_ENTRIES)
            break;
        hash = mix_data(hash, data.cFileName, &data);
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && depth < SIGNATURE_DEPTH &&
            snprintf(child, sizeof child, "%s\\%s", folder, data.cFileName) < (int)sizeof child)
            hash = walk(hash, child, depth + 1, entries);
    } while (FindNextFileA(find, &data));
    FindClose(find);
    return hash;
}

uint64_t host_net_signature(const char *path, uint64_t seed)
{
    WIN32_FILE_ATTRIBUTE_DATA info;
    uint64_t hash = mix(seed != 0 ? seed : 14695981039346656037ull, path, strlen(path) + 1);
    int entries = 0;

    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info))
        return mix(hash, "missing", 8);
    hash = mix(hash, &info.dwFileAttributes, sizeof info.dwFileAttributes);
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        return walk(hash, path, 0, &entries);
    hash = mix(hash, &info.nFileSizeHigh, sizeof info.nFileSizeHigh);
    hash = mix(hash, &info.nFileSizeLow, sizeof info.nFileSizeLow);
    return mix(hash, &info.ftLastWriteTime, sizeof info.ftLastWriteTime);
}

void host_net_random(void *user, uint8_t *out, size_t count)
{
    (void)user;
    if (BCryptGenRandom(NULL, out, (ULONG)count, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        fprintf(stderr, "no secure random source\n");
        exit(1);
    }
}

void host_net_address(const struct sockaddr_in *from, HostAddress *address)
{
    memset(address, 0, sizeof *address);
    memcpy(address->ip, &from->sin_addr, 4);
    address->ip_length = 4;
    address->port = ntohs(from->sin_port);
}

/* ---- HTTP ---- */

typedef struct HttpIn {
    char method[8];
    char path[256];
    char session[40];
    unsigned char head[HEAD_MAX + 1];
    size_t head_length;
    unsigned char body[HOST_REQUEST_MAX_BYTES + 1];
    size_t body_length;
    /* 1 when the client asked to close the connection after the answer. */
    int close;
} HttpIn;

static int wait_readable(SOCKET s, uint64_t deadline)
{
    fd_set set;
    struct timeval wait;
    uint64_t now = GetTickCount64();

    if (now >= deadline)
        return 0;
    FD_ZERO(&set);
    FD_SET(s, &set);
    wait.tv_sec = (long)((deadline - now) / 1000);
    wait.tv_usec = (long)((deadline - now) % 1000 * 1000);
    return select(0, &set, NULL, NULL, &wait) > 0;
}

#define REQUEST_QUIET (-1)

/* Read the request. Return 0 for good, an HTTP status to send, or REQUEST_QUIET when a client that reuses the
 * connection sends nothing more (the connection ends with no answer). */
static int read_request(SOCKET s, HttpIn *in, int reused)
{
    uint64_t deadline = GetTickCount64() + (reused ? KEEPALIVE_IDLE_MS : PEER_TIMEOUT_MS);
    HostHead head;
    size_t have_body;
    int status = HOST_HEAD_MORE;

    in->head_length = 0;
    while (status == HOST_HEAD_MORE) {
        int got;

        if (in->head_length >= HEAD_MAX)
            return 431;
        if (!wait_readable(s, deadline))
            return reused && in->head_length == 0 ? REQUEST_QUIET : 408;
        got = recv(s, (char *)in->head + in->head_length, (int)(HEAD_MAX - in->head_length), 0);
        if (got <= 0)
            return reused && in->head_length == 0 ? REQUEST_QUIET : 400;
        if (in->head_length == 0)
            deadline = GetTickCount64() + PEER_TIMEOUT_MS;
        in->head_length += (size_t)got;
        in->head[in->head_length] = 0;
        status = host_head_parse((char *)in->head, in->head_length, HOST_REQUEST_MAX_BYTES, &head);
    }
    if (status != 0)
        return status;
    memcpy(in->method, head.method, sizeof in->method);
    memcpy(in->path, head.path, sizeof in->path);
    memcpy(in->session, head.session, sizeof in->session);
    in->close = head.close;
    have_body = in->head_length - head.head_size;
    memcpy(in->body, in->head + head.head_size, have_body);
    in->body_length = have_body;
    while (in->body_length < head.content_length) {
        int got;

        if (!wait_readable(s, deadline))
            return 408;
        got = recv(s, (char *)in->body + in->body_length, (int)(head.content_length - in->body_length), 0);
        if (got <= 0)
            return 400;
        in->body_length += (size_t)got;
    }
    return 0;
}

static const char *status_text(int status)
{
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    default: return "Error";
    }
}

static int send_all(SOCKET s, const unsigned char *data, size_t length, uint64_t deadline)
{
    while (length > 0) {
        fd_set set;
        struct timeval wait;
        uint64_t now = GetTickCount64();
        int sent;

        if (now >= deadline)
            return 0;
        FD_ZERO(&set);
        FD_SET(s, &set);
        wait.tv_sec = (long)((deadline - now) / 1000);
        wait.tv_usec = (long)((deadline - now) % 1000 * 1000);
        if (select(0, NULL, &set, NULL, &wait) <= 0)
            return 0;
        sent = send(s, (const char *)data, length > 65536 ? 65536 : (int)length, 0);
        if (sent <= 0)
            return 0;
        data += sent;
        length -= (size_t)sent;
    }
    return 1;
}

static void answer(SOCKET s, int status, const char *type, const unsigned char *body, size_t length, int keep)
{
    char head[256];
    int n = snprintf(head, sizeof head,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: %s\r\n\r\n", status,
                     status_text(status), type, (unsigned)length, keep ? "keep-alive" : "close");
    uint64_t deadline = GetTickCount64() + SEND_TIMEOUT_MS;

    if (send_all(s, (const unsigned char *)head, (size_t)n, deadline))
        send_all(s, body, length, deadline);
}

/* Serve one connection from start to end and close it. The request and the answer need no lock. The module
 * is locked only for the decision (host_http_prepare), and the file is read and hashed after the unlock
 * (host_http_finish), so a big file never stops the thread that holds the game. */
/* The bytes of the files that the threads hold in memory now. A thread reserves the size of its file before it
 * reads it. The first reservation always works, so a file above the budget still goes out, one at a time. */
static volatile LONG g_in_flight;

static int reserve(size_t size)
{
    uint64_t deadline = GetTickCount64() + HOST_NET_FILE_WAIT_MS;

    for (;;) {
        LONG now = g_in_flight;

        if (now == 0 || (uint64_t)now + size <= HOST_NET_FILE_BUDGET) {
            if (InterlockedCompareExchange(&g_in_flight, now + (LONG)size, now) == now)
                return 1;
            continue;
        }
        if (GetTickCount64() >= deadline)
            return 0;
        Sleep(10);
    }
}

/* Serve one request. Return 1 when the connection can serve another one: the client did not ask to close it, and the
 * answer was a good one (an error ends the connection, so a confused client starts again). */
static int serve_request(Host *host, SOCKET s, const struct sockaddr_in *from, const HostNetLock *lock, int log,
                         HttpIn *in, int reused)
{
    HostHttpRequest request;
    HostHttpReply reply;
    size_t held = 0;
    int status, keep;

    status = read_request(s, in, reused);
    if (status == REQUEST_QUIET)
        return 0;
    if (status != 0) {
        answer(s, status, "text/plain", (const unsigned char *)"bad request", 11, 0);
        return 0;
    }
    memset(&request, 0, sizeof request);
    request.method = in->method;
    request.path = in->path;
    request.session = in->session[0] != 0 ? in->session : NULL;
    request.body = in->body;
    request.body_length = in->body_length;
    host_net_address(from, &request.from);
    if (lock != NULL && lock->lock != NULL)
        lock->lock(lock->user);
    host_http_prepare(host, &request, GetTickCount64(), &reply);
    if (lock != NULL && lock->unlock != NULL)
        lock->unlock(lock->user);
    if (reply.pending) {
        held = reply.file_size;
        if (!reserve(held)) {
            /* The memory budget stayed full for the whole wait. The client asks again. */
            held = 0;
            free(reply.batch);
            reply.batch = NULL;
            reply.pending = 0;
            reply.status = 503;
            reply.content_type = "text/plain";
            reply.body = NULL;
            reply.body_length = 0;
        } else {
            host_http_finish(host, &reply);
        }
    }
    if (log) {
        printf("http: %s %s -> %d (%u bytes)\n", in->method, in->path, reply.status, (unsigned)reply.body_length);
        fflush(stdout);
    }
    keep = !in->close && reply.status == 200;
    answer(s, reply.status, reply.content_type != NULL ? reply.content_type : "text/plain", reply.body,
           reply.body_length, keep);
    free(reply.body);
    if (held > 0)
        InterlockedExchangeAdd(&g_in_flight, -(LONG)held);
    return keep;
}

/* Serve one connection from start to end and close it. A client that does not ask to close it can send up to
 * KEEPALIVE_REQUESTS requests on it. */
static void handle(Host *host, SOCKET s, const struct sockaddr_in *from, const HostNetLock *lock, int log)
{
    HttpIn *in = malloc(sizeof *in);
    int served;

    if (in == NULL) {
        answer(s, 500, "text/plain", (const unsigned char *)"no memory", 9, 0);
        return;
    }
    for (served = 0; served < KEEPALIVE_REQUESTS; served++)
        if (!serve_request(host, s, from, lock, log, in, served > 0))
            break;
    free(in);
}

static void finish_socket(SOCKET s)
{
    shutdown(s, SD_SEND);
    closesocket(s);
}

void host_net_serve(Host *host, SOCKET listener, const HostNetLock *lock, int log)
{
    struct sockaddr_in from;
    int from_size = sizeof from;
    SOCKET s = accept(listener, (struct sockaddr *)&from, &from_size);

    if (s != INVALID_SOCKET) {
        handle(host, s, &from, lock, log);
        finish_socket(s);
    }
}

/* ---- the pool of connections ---- */

typedef struct Slot {
    int used;
    SOCKET socket;
    uint8_t ip[4];
} Slot;

struct HostNetPool {
    Host *host;
    SOCKET listener;
    HostNetLock lock;
    int has_lock;
    int log;
    CRITICAL_SECTION guard;
    int active;
    int max_total, max_per_ip;
    Slot slots[HOST_NET_SLOTS];
};

typedef struct Job {
    HostNetPool *pool;
    SOCKET socket;
    struct sockaddr_in from;
    int slot;
} Job;

HostNetPool *host_net_pool_create(Host *host, SOCKET listener, const HostNetLock *lock, int log)
{
    HostNetPool *pool = calloc(1, sizeof *pool);

    if (pool == NULL)
        return NULL;
    pool->host = host;
    pool->listener = listener;
    if (lock != NULL) {
        pool->lock = *lock;
        pool->has_lock = 1;
    }
    pool->log = log;
    pool->max_total = HOST_NET_DEFAULT_CONNECTIONS;
    pool->max_per_ip = HOST_NET_DEFAULT_PER_IP;
    InitializeCriticalSection(&pool->guard);
    return pool;
}

static int clamp_limit(int wanted, int fallback)
{
    if (wanted == 0)
        return fallback;
    if (wanted < 1)
        return 1;
    return wanted > HOST_NET_SLOTS ? HOST_NET_SLOTS : wanted;
}

void host_net_pool_limits(HostNetPool *pool, int total, int per_ip)
{
    EnterCriticalSection(&pool->guard);
    pool->max_total = clamp_limit(total, HOST_NET_DEFAULT_CONNECTIONS);
    pool->max_per_ip = clamp_limit(per_ip, HOST_NET_DEFAULT_PER_IP);
    LeaveCriticalSection(&pool->guard);
}

static DWORD WINAPI worker(void *argument)
{
    Job *job = argument;
    HostNetPool *pool = job->pool;
    SOCKET s = job->socket;
    int slot = job->slot;

    handle(pool->host, s, &job->from, pool->has_lock ? &pool->lock : NULL, pool->log);
    /* The slot goes first: host_net_pool_close shuts the sockets of the used slots, so it must never see a
     * socket that is already closed. */
    EnterCriticalSection(&pool->guard);
    pool->slots[slot].used = 0;
    LeaveCriticalSection(&pool->guard);
    finish_socket(s);
    free(job);
    EnterCriticalSection(&pool->guard);
    pool->active--;
    LeaveCriticalSection(&pool->guard);
    return 0;
}

/* Say no to a connection that the pool cannot take. The socket is new, so the short text fits in its buffer. */
static void turn_away(SOCKET s)
{
    static const char text[] = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";

    send(s, text, (int)sizeof text - 1, 0);
    closesocket(s);
}

void host_net_pool_poll(HostNetPool *pool, unsigned wait_ms)
{
    fd_set set;
    struct timeval wait;
    struct sockaddr_in from;
    int from_size = sizeof from, i, same = 0, free_slot = -1, in_use = 0;
    SOCKET s;
    Job *job;
    HANDLE thread;

    FD_ZERO(&set);
    FD_SET(pool->listener, &set);
    wait.tv_sec = (long)(wait_ms / 1000);
    wait.tv_usec = (long)(wait_ms % 1000 * 1000);
    if (select(0, &set, NULL, NULL, &wait) <= 0)
        return;
    s = accept(pool->listener, (struct sockaddr *)&from, &from_size);
    if (s == INVALID_SOCKET)
        return;
    EnterCriticalSection(&pool->guard);
    for (i = 0; i < HOST_NET_SLOTS; i++) {
        if (!pool->slots[i].used) {
            if (free_slot < 0)
                free_slot = i;
        } else {
            in_use++;
            if (memcmp(pool->slots[i].ip, &from.sin_addr, 4) == 0)
                same++;
        }
    }
    if (free_slot < 0 || in_use >= pool->max_total || same >= pool->max_per_ip) {
        LeaveCriticalSection(&pool->guard);
        turn_away(s);
        return;
    }
    pool->slots[free_slot].used = 1;
    pool->slots[free_slot].socket = s;
    memcpy(pool->slots[free_slot].ip, &from.sin_addr, 4);
    pool->active++;
    LeaveCriticalSection(&pool->guard);

    job = malloc(sizeof *job);
    thread = NULL;
    if (job != NULL) {
        job->pool = pool;
        job->socket = s;
        job->from = from;
        job->slot = free_slot;
        thread = CreateThread(NULL, 0, worker, job, 0, NULL);
    }
    if (thread == NULL) {
        free(job);
        EnterCriticalSection(&pool->guard);
        pool->slots[free_slot].used = 0;
        pool->active--;
        LeaveCriticalSection(&pool->guard);
        turn_away(s);
        return;
    }
    CloseHandle(thread);
}

int host_net_pool_close(HostNetPool *pool, unsigned wait_ms)
{
    uint64_t deadline = GetTickCount64() + wait_ms;
    int i, active;

    /* A worker that waits on a slow peer stops at once: its next call on the socket fails. */
    EnterCriticalSection(&pool->guard);
    for (i = 0; i < HOST_NET_SLOTS; i++)
        if (pool->slots[i].used)
            shutdown(pool->slots[i].socket, SD_BOTH);
    LeaveCriticalSection(&pool->guard);
    for (;;) {
        EnterCriticalSection(&pool->guard);
        active = pool->active;
        LeaveCriticalSection(&pool->guard);
        if (active == 0 || GetTickCount64() >= deadline)
            break;
        Sleep(10);
    }
    if (active != 0)
        return 0;
    DeleteCriticalSection(&pool->guard);
    free(pool);
    return 1;
}
