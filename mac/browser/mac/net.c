/* SPDX-License-Identifier: MPL-2.0
 *
 * mac/browser/mac/net.c - Aurora68 Browser's network: the engine's asks (engine/nsb.h, NSB_ASK_*) answered with
 * MacTCP's TCP calls on the .IPP driver, which Apple's MacTCP and Riptide both offer. Names are looked up by
 * Riptide's .IPP6 when it is there (ip6Resolve, IPv4 addresses only: the engine's connections are IPv4) and else by
 * the resolver ('dnrp') found as Apple's DNR glue finds it. The way of calling the driver is Aurora68 Play's
 * (mac/piplay/radio.c, fetch.c): parameter blocks from the heap, every call asynchronous and looked at from the
 * event loop, nothing at interrupt time, a call the driver does not finish in time left to it rather than waited
 * for ever (a program that waits for ever for a driver freezes the Mac).
 *
 * Each connection has its own stream, a 32 KB receive buffer in MacTCP and one receive outstanding at a time; what
 * a receive brings is kept until the engine takes it (NSB_ASK_RECV), and the next receive goes out then. Sending
 * copies the engine's bytes (from the ask box) and sends them asynchronously; the engine is told 0 bytes taken
 * while a send is still out, and tries again.
 */
#include "toolbox.h"
#include "a68ask.h"
#include "nsb.h"
#include "net.h"
#define __MACTCP__ 1
#include "../../piplay/IPP6.h"

short mac_PBControl(void *pb), mac_PBControlAsync(void *pb), mac_PBHGetFInfo(void *pb);
long mac_dnr_call(void *code, long sel, long a, long b, long c, long d);
void mac_dnr_result(void);
long mac_Gestalt(long sel, long *resp);
void mac_HLock(void *h), mac_HUnlock(void *h), mac_DisposHandle(void *h), mac_DisposPtr(void *p);
short mac_FindFolder(short vref, long type, int create, short *fvref, long *fdir);

enum { TCPCreate = 30, TCPActiveOpen = 32, TCPSend = 34, TCPRcv = 37, TCPAbort = 39, TCPRelease = 42 };
#define connectionClosing (-23005)
#define connectionTerminated (-23012)
#define commandTimeout    (-23016)
#define cacheFault        (-23042)
#define PB_SIZE  132
#define TCP_BUF  32768L
#define RBUF     16384L
#define SBUF     8192L
#define NCONN    10
#define IO_RESULT(pb) (*(volatile short *)((pb) + 16))

struct conn {
	short used, state;              /* NSB_NET_ */
	short rcv_out, eof, err, send_out, tcp_left;    /* tcp_left: the driver may still use tcp_buf */
	unsigned long stream;
	unsigned char *pb_ctl, *pb_rcv, *tcp_buf, *rbuf, *sbuf;
	long rpos, rlen;
	unsigned long t;
	struct { unsigned short len; void *ptr; unsigned short end; } wds;
};

static struct conn conns[NCONN + 1];
static struct A68AskBox *box;
static short ipp, ipp6;
static int tried;
static const char *why = "";

const char *net_why(void) { return why; }

static void pb_setup(unsigned char *pb, short cs, unsigned long stream)
{
	memset(pb, 0, PB_SIZE);
	*(short *)(pb + 24) = ipp;
	*(short *)(pb + 26) = cs;
	*(unsigned long *)(pb + 28) = stream;
}

/* an asynchronous call waited for a few seconds at most: 1 if the driver still has it (the block is then left) */
static short call_wait(unsigned char *pb, int secs)
{
	unsigned long t0 = LM_TICKS;
	*(void **)(pb + 12) = 0;
	mac_PBControlAsync(pb);
	while (IO_RESULT(pb) > 0)
		if (LM_TICKS - t0 >= (unsigned long)secs * 60)
			return 1;
	return IO_RESULT(pb);
}

static short driver_open(const char *name, short *ref)
{
	ParamBlock pb;
	unsigned char n[16];
	memset(&pb, 0, sizeof pb);
	pb.ioNamePtr = pstr(n, name);
	if (mac_PBOpen(&pb))
		return 0;
	*ref = pb.ioRefNum;
	return 1;
}

int net_init(struct A68AskBox *b)
{
	long v = 0;
	box = b;
	if (tried)
		return ipp != 0;
	tried = 1;
	if (LM_SYSVERSION >= 0x0604 && !mac_Gestalt((long)gestaltIPP6, &v) && v >= 1)
		driver_open(".IPP6", &ipp6);
	if (!driver_open(".IPP", &ipp)) {
		why = "MacTCP is not there: Aurora68 Browser needs MacTCP or Riptide.";
		return 0;
	}
	return 1;
}

/* ---- names ----------------------------------------------------------------------------------------------- */

struct hostInfo { long rtnCode; char cname[255]; char pad; unsigned long addr[4]; };
_Static_assert(__builtin_offsetof(struct hostInfo, addr) == 260, "hostInfo");
enum { OPENRESOLVER = 1, STRTOADDR = 3 };
#define NLOOK 8
static struct look {
	short used, how;                /* how: 1 found at once, 2 the DNR, 3 .IPP6 */
	unsigned long addr;
	struct hostInfo hi;
	volatile long done;
	IP6iopb *pb;
	IP6Address res[4];
	char name[256];
	unsigned long t;
} looks[NLOOK + 1];
static void **dnr_h;

static short search_folder(long type, long creator, short vref, long dir)
{
	ParamBlock pb;
	unsigned char name[64];
	short i;
	for (i = 1; i < 400; i++) {
		short ref;
		memset(&pb, 0, sizeof pb);
		pb.ioNamePtr = name;
		pb.ioVRefNum = vref;
		pb.u.f.ioFDirIndex = i;
		pb.u.f.ioFlNum = dir;
		if (mac_PBHGetFInfo(&pb))
			return -1;
		if (pb.u.f.fdType != type || pb.u.f.fdCreator != creator)
			continue;
		ref = LM_SYSVERSION >= 0x0700 ? HOpenResFile(vref, dir, name, 1) : OpenRFPerm(name, vref, 1);
		if (ref == -1)
			continue;
		if (!GetIndResource(TYPE('d', 'n', 'r', 'p'), 1)) {
			CloseResFile(ref);
			continue;
		}
		return ref;
	}
	return -1;
}

/* Apple's DNR glue's order (as Aurora68 Play's radio.c): Control Panels 'cdev' 'ztcp', System Folder 'cdev' 'mtcp',
   Control Panels 'cdev' 'mtcp', else a 'dnrp' in the System file */
static int open_resolver(void)
{
	short vref = *(volatile short *)0x210, cvref = vref, ref;
	long dir = 0, cdir = 0;
	void **h;
	if (dnr_h)
		return 1;
	if (LM_SYSVERSION >= 0x0700) {
		mac_FindFolder(-32768, TYPE('m', 'a', 'c', 's'), 0, &vref, &dir);
		mac_FindFolder(-32768, TYPE('c', 't', 'r', 'l'), 0, &cvref, &cdir);
	}
	ref = search_folder(TYPE('c', 'd', 'e', 'v'), TYPE('z', 't', 'c', 'p'), cvref, cdir);
	if (ref == -1) ref = search_folder(TYPE('c', 'd', 'e', 'v'), TYPE('m', 't', 'c', 'p'), vref, dir);
	if (ref == -1) ref = search_folder(TYPE('c', 'd', 'e', 'v'), TYPE('m', 't', 'c', 'p'), cvref, cdir);
	h = (void **)GetIndResource(TYPE('d', 'n', 'r', 'p'), 1);
	if (!h) {
		if (ref != -1) CloseResFile(ref);
		return 0;
	}
	DetachResource(h);
	if (ref != -1) CloseResFile(ref);
	mac_HLock(h);
	if ((short)mac_dnr_call(*h, OPENRESOLVER, 0, 0, 0, 0)) {
		mac_HUnlock(h);
		mac_DisposHandle(h);
		return 0;
	}
	dnr_h = h;
	return 1;
}

static int same(const char *a, const char *b)
{
	for (; *a && (*a | 32) == (*b | 32); a++, b++) { }
	return !*a && !*b;
}

static int dotted(const char *h, unsigned long *a)
{
	unsigned long v = 0, part;
	int n;
	for (n = 0; n < 4; n++) {
		if (*h < '0' || *h > '9') return 0;
		for (part = 0; *h >= '0' && *h <= '9'; h++) part = part * 10 + (unsigned long)(*h - '0');
		if (part > 255) return 0;
		v = v << 8 | part;
		if (n < 3 && *h++ != '.') return 0;
	}
	if (*h) return 0;
	*a = v;
	return 1;
}

static uint32_t resolve(void)
{
	struct look *l = 0;
	short i;
	for (i = 1; i <= NLOOK; i++)
		if (!looks[i].used) { l = &looks[i]; break; }
	if (!l) {                                       /* all in use: the oldest finished one is reused */
		for (i = 1; i <= NLOOK; i++)
			if (looks[i].how != 3 || !looks[i].pb || looks[i].pb->ioResult <= 0) { l = &looks[i]; break; }
		if (!l) return 0;
	}
	memset(&l->hi, 0, sizeof l->hi);
	l->used = 1;
	l->addr = 0;
	l->done = 0;
	l->t = LM_TICKS;
	box->path[255] = 0;
	memcpy(l->name, box->path, 256);
	if (same(l->name, "localhost")) { l->addr = 0x7F000001UL; l->how = 1; return (uint32_t)(l - looks); }
	if (dotted(l->name, &l->addr)) { l->how = 1; return (uint32_t)(l - looks); }
	if (ipp6) {
		if (!l->pb && !(l->pb = mac_newptr(sizeof(IP6iopb)))) return 0;
		memset(l->pb, 0, sizeof(IP6iopb));
		l->pb->ioCRefNum = ipp6;
		l->pb->csCode = ip6Resolve;
		l->pb->csParam.resolve.hostName = l->name;
		l->pb->csParam.resolve.flags = kIP6OrderIPv4First | kIP6OnlyIPv4;
		l->pb->csParam.resolve.results = l->res;
		l->pb->csParam.resolve.maxResults = 4;
		mac_PBControlAsync(l->pb);
		l->how = 3;
		return (uint32_t)(l - looks);
	}
	if (!open_resolver()) {
		why = "MacTCP's name resolver was not found.";
		return 0;
	}
	l->how = 2;
	{
		long r = (short)mac_dnr_call(*dnr_h, STRTOADDR, (long)l->name, (long)&l->hi, (long)mac_dnr_result, (long)&l->done);
		if (r && r != cacheFault) { l->hi.rtnCode = r; l->done = 1; }
		else if (!r) l->done = 1;
	}
	return (uint32_t)(l - looks);
}

static uint32_t resolved(uint32_t t)
{
	struct look *l;
	if (t < 1 || t > NLOOK || !looks[t].used) return 2;
	l = &looks[t];
	switch (l->how) {
	case 1:
		box->value = l->addr;
		l->used = 0;
		return 1;
	case 2:
		if (!l->done) return LM_TICKS - l->t > 30 * 60 ? (l->used = 0, 2) : 0;
		l->used = 0;
		if (l->hi.rtnCode || !l->hi.addr[0]) return 2;
		box->value = l->hi.addr[0];
		return 1;
	case 3: {
		short k;
		if (l->pb->ioResult > 0) {
			if (LM_TICKS - l->t < 30 * 60) return 0;
			l->pb = 0;                                 /* the driver keeps it: a new block next time */
			l->used = 0;
			return 2;
		}
		l->used = 0;
		if (l->pb->ioResult) return 2;
		for (k = 0; k < (short)l->pb->csParam.resolve.count && k < 4; k++)
			if (IP6_IS_V4(&l->res[k])) {
				box->value = IP6_GET_V4(&l->res[k]);
				return 1;
			}
		return 2;
	}
	}
	return 2;
}

/* ---- connections ----------------------------------------------------------------------------------------- */

static void rcv_issue(struct conn *c)
{
	pb_setup(c->pb_rcv, TCPRcv, c->stream);
	c->pb_rcv[32] = 0;                              /* commandTimeoutValue: none (the engine has its own) */
	*(unsigned char **)(c->pb_rcv + 36) = c->rbuf;
	*(unsigned short *)(c->pb_rcv + 40) = (unsigned short)RBUF;
	*(void **)(c->pb_rcv + 12) = 0;
	c->rcv_out = 1;
	mac_PBControlAsync(c->pb_rcv);
}

/* the blocks of a connection the driver may still write into: left to it, never reused (a few hundred bytes) */
static void forget(struct conn *c)
{
	if (c->pb_ctl && IO_RESULT(c->pb_ctl) <= 0) mac_DisposPtr(c->pb_ctl);
	if (c->pb_rcv && IO_RESULT(c->pb_rcv) <= 0 && !c->rcv_out) mac_DisposPtr(c->pb_rcv);
	if (c->sbuf && !c->send_out) mac_DisposPtr(c->sbuf);
	if (c->rbuf && !c->rcv_out) mac_DisposPtr(c->rbuf);
	if (c->tcp_buf && !c->tcp_left) mac_DisposPtr(c->tcp_buf);
	memset(c, 0, sizeof *c);
}

static uint32_t open_conn(uint32_t ip, uint32_t port)
{
	struct conn *c = 0;
	short i, e;
	for (i = 1; i <= NCONN; i++)
		if (!conns[i].used) { c = &conns[i]; break; }
	if (!c || !ipp) return 0;
	memset(c, 0, sizeof *c);
	c->pb_ctl = mac_newptr(PB_SIZE);
	c->pb_rcv = mac_newptr(PB_SIZE);
	c->tcp_buf = mac_newptr(TCP_BUF);
	c->rbuf = mac_newptr(RBUF);
	c->sbuf = mac_newptr(SBUF);
	if (!c->pb_ctl || !c->pb_rcv || !c->tcp_buf || !c->rbuf || !c->sbuf) {
		if (c->pb_ctl) mac_DisposPtr(c->pb_ctl);
		if (c->pb_rcv) mac_DisposPtr(c->pb_rcv);
		if (c->tcp_buf) mac_DisposPtr(c->tcp_buf);
		if (c->rbuf) mac_DisposPtr(c->rbuf);
		if (c->sbuf) mac_DisposPtr(c->sbuf);
		memset(c, 0, sizeof *c);
		return 0;
	}
	c->used = 1;
	pb_setup(c->pb_ctl, TCPCreate, 0);
	*(unsigned char **)(c->pb_ctl + 32) = c->tcp_buf;
	*(unsigned long *)(c->pb_ctl + 36) = TCP_BUF;
	e = call_wait(c->pb_ctl, 5);
	if (e) {
		if (e == 1) {                               /* the driver did not answer: the block and the buffer are its */
			c->pb_ctl = 0;
			c->tcp_left = 1;
		}
		c->state = NSB_NET_CLOSED;
		c->err = 1;
		return (uint32_t)i;
	}
	c->tcp_left = 1;
	c->stream = *(unsigned long *)(c->pb_ctl + 28);
	pb_setup(c->pb_ctl, TCPActiveOpen, c->stream);
	c->pb_ctl[32] = 20;                             /* ulpTimeoutValue: 20 s to connect */
	c->pb_ctl[33] = 1;                              /* ulpTimeoutAction: abort */
	c->pb_ctl[34] = 0xC0;                           /* validityFlags */
	*(unsigned long *)(c->pb_ctl + 36) = ip;        /* remoteHost */
	*(unsigned short *)(c->pb_ctl + 40) = (unsigned short)port;
	*(void **)(c->pb_ctl + 12) = 0;
	mac_PBControlAsync(c->pb_ctl);
	c->state = NSB_NET_CONNECTING;
	c->t = LM_TICKS;
	return (uint32_t)i;
}

/* what a finished receive brought, and the connection's state */
static void service(struct conn *c)
{
	if (c->state == NSB_NET_CONNECTING) {
		short r = IO_RESULT(c->pb_ctl);
		if (r > 0) return;
		if (r) { c->state = NSB_NET_CLOSED; c->err = 1; return; }
		c->state = NSB_NET_OPEN;
		rcv_issue(c);
		return;
	}
	if (c->state != NSB_NET_OPEN) return;
	if (c->rcv_out && IO_RESULT(c->pb_rcv) <= 0) {
		short r = IO_RESULT(c->pb_rcv);
		c->rcv_out = 0;
		if (!r) {
			c->rpos = 0;
			c->rlen = *(unsigned short *)(c->pb_rcv + 40);
		} else if (r == connectionClosing || r == connectionTerminated) {
			c->eof = 1;
		} else if (r == commandTimeout) {
			rcv_issue(c);
		} else {
			c->err = 1;
		}
	}
	if (c->send_out && IO_RESULT(c->pb_ctl) <= 0) {
		c->send_out = 0;
		if (IO_RESULT(c->pb_ctl)) c->err = 1;
	}
}

static uint32_t conn_state(uint32_t n)
{
	struct conn *c;
	if (n < 1 || n > NCONN || !conns[n].used) return NSB_NET_CLOSED;
	c = &conns[n];
	service(c);
	box->value = (unsigned long)(c->rlen - c->rpos);
	if (c->state == NSB_NET_OPEN && c->err) return NSB_NET_CLOSED;
	return (uint32_t)c->state;
}

static uint32_t conn_send(uint32_t n, uint32_t len)
{
	struct conn *c;
	if (n < 1 || n > NCONN || !conns[n].used) return NSB_NET_ERR;
	c = &conns[n];
	service(c);
	if (c->err || c->state != NSB_NET_OPEN) return NSB_NET_ERR;
	if (c->send_out) return 0;
	if (len > SBUF) len = SBUF;
	if (len > A68BOX_DATA) len = A68BOX_DATA;
	memcpy(c->sbuf, box->data, len);
	c->wds.len = (unsigned short)len;
	c->wds.ptr = c->sbuf;
	c->wds.end = 0;
	pb_setup(c->pb_ctl, TCPSend, c->stream);
	c->pb_ctl[32] = 30;                             /* ulpTimeoutValue */
	c->pb_ctl[33] = 1;
	c->pb_ctl[34] = 0xC0;
	c->pb_ctl[35] = 1;                              /* pushFlag */
	*(void **)(c->pb_ctl + 38) = &c->wds;
	*(void **)(c->pb_ctl + 12) = 0;
	c->send_out = 1;
	mac_PBControlAsync(c->pb_ctl);
	return len;
}

static uint32_t conn_recv(uint32_t n, uint32_t most)
{
	struct conn *c;
	long k;
	if (n < 1 || n > NCONN || !conns[n].used) return NSB_NET_ERR;
	c = &conns[n];
	service(c);
	if (c->rpos < c->rlen) {
		k = c->rlen - c->rpos;
		if (k > (long)most) k = (long)most;
		if (k > (long)A68BOX_DATA) k = (long)A68BOX_DATA;
		memcpy(box->data, c->rbuf + c->rpos, (unsigned long)k);
		c->rpos += k;
		if (c->rpos >= c->rlen && !c->eof && !c->err && !c->rcv_out && c->state == NSB_NET_OPEN)
			rcv_issue(c);
		return (uint32_t)k;
	}
	if (c->eof) return NSB_NET_EOF;
	if (c->err) return NSB_NET_ERR;
	if (c->state == NSB_NET_OPEN && !c->rcv_out) rcv_issue(c);
	return 0;
}

static void conn_close(uint32_t n)
{
	struct conn *c;
	unsigned char *pb;
	if (n < 1 || n > NCONN || !conns[n].used) return;
	c = &conns[n];
	if (c->stream) {
		pb = mac_newptr(PB_SIZE);
		if (pb) {
			short e;
			pb_setup(pb, TCPAbort, c->stream);
			e = call_wait(pb, 3);
			if (e != 1) {
				pb_setup(pb, TCPRelease, c->stream);
				e = call_wait(pb, 3);
			}
			if (e != 1) {
				mac_DisposPtr(pb);
				c->tcp_left = 0;                        /* the stream is gone: its buffer is ours again */
				c->rcv_out = c->send_out = 0;           /* and so are the blocks its calls had */
				if (c->pb_ctl && IO_RESULT(c->pb_ctl) > 0) c->pb_ctl = 0;
				if (c->pb_rcv && IO_RESULT(c->pb_rcv) > 0) c->pb_rcv = 0;
			}
		}
	}
	forget(c);
}

void net_close_all(void)
{
	short i;
	for (i = 1; i <= NCONN; i++)
		if (conns[i].used)
			conn_close((uint32_t)i);
}

/* the engine's network asks; 0xFFFFFFFF for one that is not the network's */
uint32_t net_ask(uint32_t code, uint32_t a0, uint32_t a1)
{
	switch (code) {
	case NSB_ASK_RESOLVE:
		return ipp || net_init(box) ? resolve() : 0;
	case NSB_ASK_RESOLVED:
		return resolved(a0);
	case NSB_ASK_OPEN:
		return open_conn(a0, a1);
	case NSB_ASK_STATE:
		return conn_state(a0);
	case NSB_ASK_SEND:
		return conn_send(a0, a1);
	case NSB_ASK_RECV:
		return conn_recv(a0, a1);
	case NSB_ASK_CLOSE:
		conn_close(a0);
		return 0;
	case NSB_ASK_RANDOM: {
		Point p;
		GetMouse(&p);
		return (uint32_t)(LM_TICKS * 2654435761UL) ^ (uint32_t)LM_TIME ^ ((uint32_t)p.h << 16 | (uint16_t)p.v);
	}
	case NSB_ASK_YIELD:
		return 0;
	}
	return 0xFFFFFFFFUL;
}
