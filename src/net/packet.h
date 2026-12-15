/* The packets of the game: a bit stream to write and to read. See packet.c. */
#ifndef SR_PACKET_H
#define SR_PACKET_H

#include <stdint.h>

#include "../overrosa/common/content_limits.h"
#include "sr_types.h"

/* The key of an item in event 5, in memory: the item index, the active flag and the item type. The index has
 * SR_ITEM_KEY_BITS bits (sr_types.h). On the wire it has wire_index_bits() bits, so the reader and the writer move it. */
#define ITEM_KEY_INDEX_MASK ((1u << SR_ITEM_KEY_BITS) - 1)
#define ITEM_KEY_ACTIVE_SHIFT SR_ITEM_KEY_BITS
#define ITEM_KEY_TYPE_SHIFT (SR_ITEM_KEY_BITS + 1)

int pbitwrite(const uint32_t *value, uint32_t bits);
int pbitread(uint32_t *value, uint32_t bits);
int pbitwritenego(const uint32_t *value, uint32_t bits);
int pbitreadnego(uint32_t *value, uint32_t bits);
int cs_pwrite(const void *data, int size, int count);
int cs_pread(void *dst, int size, int count);
int packet_complete(uint8_t type);
int recvpacket(void);

/* A filter that sees each datagram before the game does. It returns 1 when it used the packet: the game
 * then never sees it. The OverRosa host sets it. "from" is the address of the sender as the socket gave it. NULL (the
 * default) gives every packet to the game. */
typedef int (*PacketFilter)(uintptr_t socket, const uint8_t *packet, int length, const void *from, int from_length);
extern PacketFilter sr_packet_filter;

/* The width of the item type in the packets. The server asks for the version of the peer of a connection (the host
 * of OverRosa knows it) and sets sr_wide_items for each connection that it writes. The client sets sr_wide_items for
 * its whole connection after the join flow agreed on version 2. With sr_wide_items at 0 the packets are the ones of
 * the original game, and an item type above the base types is written as type 0 (the stand-in of S7 replaces it). */
typedef int (*PeerApi)(uint32_t ip, int port);
extern PeerApi sr_peer_api;
/* 0: the server never uses an index above the tables of the original game, so a client of the original game can always
 * join. The host sets it when the server accepts such clients (net/server.c, update_entity_limits). */
extern int sr_wide_allowed;
extern int sr_wide_items;
/* The bits of the index of an item or an object in the packets: 10 for the original game, 12 for two peers of version 2. */
static __inline uint32_t wire_index_bits(void)
{
    return sr_wide_items ? CONTENT_WIRE_WIDE_INDEX_BITS : CONTENT_WIRE_INDEX_BITS;
}
/* The bits of the vehicle of a human in the packets: 8 for the original game, 12 for two peers of version 2. */
static __inline uint32_t wire_vehicle_bits(void)
{
    return sr_wide_items ? CONTENT_WIRE_WIDE_INDEX_BITS : 8;
}

void sendpacket(uint32_t ip, uint16_t port);
void packangle(const float *angle, uint32_t bits);
void packposition(const vec3 *pos);
void packorientation(const vec3 *dir, uint32_t bits);
void unpackorientation(vec3 *out, uint32_t bits);
void packscalar(const float *x, float range, uint32_t bits);
float unpackscalar(uint32_t raw, uint32_t bits);
void unpackangle(float *out, uint32_t bits);
void packunitvector(uint32_t out[3], const float v[3], uint8_t bits);
void packpositiondelta(const vec3 *a, const vec3 *b, float range, uint32_t bits);
void unpackpositiondelta(vec3 *out, const vec3 *ref, float range, uint32_t bits);

#endif /* SR_PACKET_H */
