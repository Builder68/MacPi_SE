/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/plat_host.c - the engine's platform on Linux, for the host test (host/hostmain.c): the clock,
 * the network asks over POSIX sockets, the ask box, and Mac addresses as indices into a table of the test's
 * buffers (the engine is given 32-bit addresses, as on the Mac).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include "nsbeng.h"
#include "a68ask.h"
#include "plat_host.h"

static struct A68AskBox box;
static void *regs[16];
static uint32_t reg_len[16];

nsb_addr host_register(int slot, void *p, uint32_t len)
{
	regs[slot] = p;
	reg_len[slot] = len;
	return (nsb_addr)(0x10000000u + (uint32_t)slot * 0x01000000u);
}

void *nsb_mac(nsb_addr a, uint32_t len)
{
	uint32_t slot = (a - 0x10000000u) / 0x01000000u, off = (a - 0x10000000u) % 0x01000000u;
	if (a < 0x10000000u || slot >= 16 || !regs[slot] || off + len > reg_len[slot])
		return NULL;
	return (char *)regs[slot] + off;
}

uint64_t nsb_micros(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

uint32_t nsb_unix_time(void) { return (uint32_t)time(NULL); }
void nsb_set_clock(uint32_t unix_now) { (void)unix_now; }
struct A68AskBox *nsb_box(void) { return &box; }

void nsb_log(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

/* ---- the network ------------------------------------------------------------------------------------------- */

#define NCONN 16
static int fds[NCONN + 1];
static int connecting[NCONN + 1];
static uint32_t resolved[64];
static int nres = 1;
int host_net_log;

static uint32_t net(uint32_t code, uint32_t a0, uint32_t a1)
{
	switch (code) {
	case NSB_ASK_RESOLVE: {
		struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res = NULL;
		uint32_t t = (uint32_t)nres;
		if (nres >= 64) nres = 1, t = 1;
		nres++;
		resolved[t] = 0;
		if (getaddrinfo(box.path, NULL, &hints, &res) == 0 && res) {
			resolved[t] = ntohl(((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr);
			freeaddrinfo(res);
		}
		if (host_net_log) fprintf(stderr, "net: resolve %s -> %08x\n", box.path, resolved[t]);
		return t;
	}
	case NSB_ASK_RESOLVED:
		if (a0 >= 64 || !resolved[a0]) return 2;
		box.value = resolved[a0];
		return 1;
	case NSB_ASK_OPEN: {
		struct sockaddr_in sa = { .sin_family = AF_INET, .sin_port = htons((uint16_t)a1), .sin_addr.s_addr = htonl(a0) };
		int i, fd;
		for (i = 1; i <= NCONN && fds[i]; i++) { }
		if (i > NCONN) return 0;
		fd = socket(AF_INET, SOCK_STREAM, 0);
		if (fd < 0) return 0;
		fcntl(fd, F_SETFL, O_NONBLOCK);
		if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0 && errno != EINPROGRESS) {
			close(fd);
			fd = -1;
		}
		fds[i] = fd < 0 ? -1 : fd;
		connecting[i] = 1;
		if (host_net_log) fprintf(stderr, "net: open %08x:%u -> %d\n", a0, a1, i);
		return (uint32_t)i;
	}
	case NSB_ASK_STATE: {
		int fd;
		if (a0 < 1 || a0 > NCONN || !fds[a0]) return NSB_NET_CLOSED;
		fd = fds[a0];
		if (fd < 0) return NSB_NET_CLOSED;
		if (connecting[a0]) {
			struct pollfd p = { .fd = fd, .events = POLLOUT };
			int err = 0;
			socklen_t l = sizeof err;
			if (poll(&p, 1, 0) == 0) return NSB_NET_CONNECTING;
			getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l);
			if (err) return NSB_NET_CLOSED;
			connecting[a0] = 0;
		}
		return NSB_NET_OPEN;
	}
	case NSB_ASK_SEND: {
		ssize_t n;
		if (a0 < 1 || a0 > NCONN || fds[a0] <= 0) return NSB_NET_ERR;
		n = send(fds[a0], box.data, a1, MSG_NOSIGNAL);
		if (n < 0) return errno == EAGAIN ? 0 : NSB_NET_ERR;
		return (uint32_t)n;
	}
	case NSB_ASK_RECV: {
		ssize_t n;
		if (a0 < 1 || a0 > NCONN || fds[a0] <= 0) return NSB_NET_ERR;
		if (a1 > sizeof box.data) a1 = sizeof box.data;
		n = recv(fds[a0], box.data, a1, 0);
		if (n < 0) return errno == EAGAIN ? 0 : NSB_NET_ERR;
		if (n == 0) return NSB_NET_EOF;
		return (uint32_t)n;
	}
	case NSB_ASK_CLOSE:
		if (a0 >= 1 && a0 <= NCONN && fds[a0]) {
			if (fds[a0] > 0) close(fds[a0]);
			fds[a0] = 0;
		}
		return 0;
	case NSB_ASK_RANDOM:
		return (uint32_t)rand() ^ (uint32_t)nsb_micros();
	case NSB_ASK_YIELD:
		return 0;
	}
	return 0xFFFFFFFFu;
}

uint32_t nsb_ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	(void)a2; (void)a3; (void)a4;
	return net(code, a0, a1);
}
