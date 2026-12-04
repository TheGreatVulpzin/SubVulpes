/* The packets of the game: a bit stream to write and to read. See packet.c. */
#ifndef SR_PACKET_H
#define SR_PACKET_H

#include <stdint.h>

#include "sr_types.h"

int pbitwrite(const uint32_t *value, uint32_t bits);
int pbitread(uint32_t *value, uint32_t bits);
int pbitwritenego(const uint32_t *value, uint32_t bits);
int pbitreadnego(uint32_t *value, uint32_t bits);
int cs_pwrite(const void *data, int size, int count);
int cs_pread(void *dst, int size, int count);
int packet_complete(uint8_t type);
int recvpacket(void);

/* A filter that sees each datagram before the game does. It returns 1 when it used the packet: the game
 * then never sees it. The OverRosa host sets it. "from" is the address of the sender as the socket gave it.
 * NULL (the default) gives every packet to the game. */
typedef int (*PacketFilter)(uintptr_t socket, const uint8_t *packet, int length, const void *from, int from_length);
extern PacketFilter sr_packet_filter;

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
