/* Octets in network order (big-endian), IPv4 addresses as text and seconds
 * out of the loop's clock: the small helpers srv's packet code shares, one
 * copy for every file that used to keep its own. Ours; written for this
 * project. */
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

/* Seconds of the loop's clock, counted on: now_ms / 1000 itself goes from
 * 4294967 back to 0 every 49.7 days, and a time "until" kept in it would
 * then be weeks away. Zeroed at first; asked at least once in 24 days. */
typedef struct { uint32_t s, at_ms; } secs_t;
static inline uint32_t secs_count(secs_t *c, uint32_t now_ms)
{
    uint32_t d = (now_ms - c->at_ms) / 1000u;
    c->at_ms += d * 1000u;
    return c->s += d;
}

#endif
