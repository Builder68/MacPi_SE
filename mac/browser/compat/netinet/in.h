/* compat/netinet/in.h (SPDX-License-Identifier: GPL-2.0-only) */
#ifndef COMPAT_NETINET_IN_H
#define COMPAT_NETINET_IN_H
#include <stdint.h>
#include <sys/socket.h>
typedef uint32_t in_addr_t;
typedef uint16_t in_port_t;
struct in_addr {
	in_addr_t s_addr;
};
struct in6_addr {
	uint8_t s6_addr[16];
};
#endif
