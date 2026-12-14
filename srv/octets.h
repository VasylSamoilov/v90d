/* Octets in network order (big-endian) and IPv4 addresses as text: the
 * small helpers srv's packet code shares, one copy for every file that
 * used to keep its own. Ours; written for this project. */
#ifndef V90D_OCTETS_H
#define V90D_OCTETS_H
#include <stdint.h>
#include <stdio.h>

/* 16 and 32 bits at p, most significant octet first */
static inline unsigned rd16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static inline void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* ip (host order) as a dotted quad in buf, which it returns */
static inline const char *ip_str(uint32_t ip, char buf[16])
{
    snprintf(buf, 16, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16) & 255, (unsigned)(ip >> 8) & 255, (unsigned)ip & 255);
    return buf;
}

#endif
