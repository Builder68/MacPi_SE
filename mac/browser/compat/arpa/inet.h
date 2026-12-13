/* compat/arpa/inet.h (SPDX-License-Identifier: GPL-2.0-only): both Macs and the Pi's ARM image are big-endian */
#ifndef COMPAT_ARPA_INET_H
#define COMPAT_ARPA_INET_H
#include <netinet/in.h>
#define htonl(x) ((uint32_t)(x))
#define ntohl(x) ((uint32_t)(x))
#define htons(x) ((uint16_t)(x))
#define ntohs(x) ((uint16_t)(x))
int inet_aton(const char *cp, struct in_addr *inp);
int inet_pton(int af, const char *src, void *dst);
#endif
