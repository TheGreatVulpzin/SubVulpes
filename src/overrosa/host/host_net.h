/* The system side of the host module on Windows: the disk, the secure random bytes and the HTTP service of the
 * offer and the files. The service program (host_service.c) and the game server both use it. */
#ifndef OVERROSA_HOST_NET_H
#define OVERROSA_HOST_NET_H

#include <stdint.h>
#include <stddef.h>

#include <winsock2.h>

#include "host.h"

/* The disk for HostConfig.fs. A link never reaches the module. */
extern const HostFs host_net_fs;

/* A number that changes when a file under "path" is added, removed or changed (its name, size or time). A
 * file or a missing path also works. Links are skipped, as the disk of the module skips them. Give the
 * result of another path as "seed" to join several paths in one number, or 0. A server compares it with
 * the last value to see that the mod folder changed. */
uint64_t host_net_signature(const char *path, uint64_t seed);

/* The secure random source for HostConfig.random. It stops the program when the system has none. */
void host_net_random(void *user, uint8_t *out, size_t count);

/* The address of a datagram or a connection as the module wants it. */
void host_net_address(const struct sockaddr_in *from, HostAddress *address);

/* Two functions that make a call of the module exclusive. The server calls the module from its own thread (the
 * packets) and from the HTTP thread. Both can be NULL when only one thread calls it. */
typedef struct HostNetLock {
    void (*lock)(void *user);
    void (*unlock)(void *user);
    void *user;
} HostNetLock;

/* Accept one connection on the listening socket, read the request with time limits, call host_http, send the
 * answer and close. "log" is 1 to write one line for each request on the standard output. */
void host_net_serve(Host *host, SOCKET listener, const HostNetLock *lock, int log);

/* Many connections at the same time. A thread serves each connection, so a slow peer holds only its own
 * thread. The pool takes at most "total" connections, and at most "per_ip" from one IP address (the numbers
 * of host_net_pool_limits). Another connection gets "503" at once. The files that the threads hold in memory
 * at the same time have a budget (HOST_NET_FILE_BUDGET): a thread that would pass it waits for the others, up
 * to HOST_NET_FILE_WAIT_MS, so a crowd that downloads big files queues instead of filling the memory.
 * The module is locked only for the decision, and the file is read and hashed with no lock. Every call of a
 * pool must come from one thread, except host_net_pool_limits. */
#define HOST_NET_SLOTS 256
#define HOST_NET_DEFAULT_CONNECTIONS 64
#define HOST_NET_DEFAULT_PER_IP 16
#define HOST_NET_FILE_BUDGET (256u * 1024u * 1024u)
/* The client waits 10 seconds for the first byte of an answer. */
#define HOST_NET_FILE_WAIT_MS 8000u

typedef struct HostNetPool HostNetPool;

/* The pool does not own the socket or the host. Return NULL when the memory fails. */
HostNetPool *host_net_pool_create(Host *host, SOCKET listener, const HostNetLock *lock, int log);

/* Set the limits. 0 means the default (HOST_NET_DEFAULT_CONNECTIONS, HOST_NET_DEFAULT_PER_IP). A value is kept
 * between 1 and HOST_NET_SLOTS. A connection that is open stays open when the limit goes down. Any thread
 * may call it, at any time. */
void host_net_pool_limits(HostNetPool *pool, int total, int per_ip);

/* Wait up to "wait_ms" for a connection. When one comes, start its thread. */
void host_net_pool_poll(HostNetPool *pool, unsigned wait_ms);

/* Stop every connection, wait up to "wait_ms" for the threads, and free the pool. Return 0 when a thread is
 * still alive: the pool and the host must then stay in memory, because the thread uses them. */
int host_net_pool_close(HostNetPool *pool, unsigned wait_ms);

#endif /* OVERROSA_HOST_NET_H */
