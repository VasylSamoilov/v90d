/* See webtv.h. */
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include "bbsdial.h"
#include "webtv.h"

uint32_t webtv_pick(const struct addrinfo *ai)
{
    for (; ai; ai = ai->ai_next) {
        const struct sockaddr_in *s;
        uint32_t a;
        if (ai->ai_family != AF_INET || !ai->ai_addr || ai->ai_addrlen < sizeof *s) continue;
        s = (const struct sockaddr_in *)(const void *)ai->ai_addr;
        a = ntohl(s->sin_addr.s_addr);
        if (bbsdial_is_public(a)) return a;
    }
    return 0;
}
