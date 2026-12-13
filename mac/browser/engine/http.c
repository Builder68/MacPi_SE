/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/http.c - Aurora68 Browser's fetcher for http: and https: URLs, in place of NetSurf's curl one.
 *
 * The network is the Mac's: names, connections, sending and receiving are asks (engine/nsb.h, NSB_ASK_*) that the
 * Mac program serves with MacTCP or Riptide's MacTCP interface, without waiting (an ask answers what there is
 * now). TLS is BearSSL's, here in the engine (on the ARM: the Pi does the cryptography, the 68k only moves bytes),
 * with the trust anchors made from Mozilla's list (tools/mkta.py). Every fetch is a state machine run by NetSurf's
 * fetcher poll: look the name up, connect, the TLS handshake, send the request, read the answer's head, then its
 * body (Content-Length, chunked, or to the end), handing it to NetSurf as it comes.
 *
 * HTTP/1.1 with "Connection: close", one fetch per connection; Accept-Encoding gzip (zlib inflates).
 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <zlib.h>
#include <nsutils/base64.h>

#include "nsbeng.h"
#include "a68ask.h"
#include "bearssl.h"

#include "utils/nsurl.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/useragent.h"
#include "utils/nsoption.h"
#include "utils/corestrings.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "content/urldb.h"
#include "netsurf/ssl_certs.h"

/* tls_ta.c, made by tools/mkta.py */
extern const br_x509_trust_anchor nsb_tas[];
extern const size_t nsb_tas_n;
extern const uint32_t nsb_build_time;

#define RECV_MAX 16384u
#define CONNECT_MS 30000u
#define IDLE_MS 60000u
#define TLS_KEEP 4                      /* certificates of a chain kept for NetSurf's page information */
#define TLS_KEEP_MAX 16384u

enum st { S_RESOLVE, S_CONNECT, S_SEND, S_HEAD, S_BODY, S_DONE };

struct tls {
	br_ssl_client_context sc;
	br_x509_minimal_context xc;
	const br_x509_class *wrap_vt;           /* the wrapper around xc (always): keeps the chain for NetSurf */
	bool insecure;                          /* the owner accepted this site's certificate */
	int ncert, cur;                         /* the certificates kept (leaf first), the one coming in */
	uint8_t *der[TLS_KEEP];
	uint32_t der_len[TLS_KEEP], der_cap[TLS_KEEP];
	unsigned x509_err;                      /* what the minimal engine said about the chain */
	br_x509_decoder_context dc;             /* the leaf's key, decoded without checks, for an accepted site */
	unsigned char buf[BR_SSL_BUFSIZE_BIDI];
};

struct hf {
	struct hf *next;
	struct fetch *handle;
	nsurl *url;
	char *host;
	int port;
	bool https, only_2xx, aborted, in_cb, finished;
	char *req;
	size_t req_len, req_sent;
	enum st st;
	uint32_t token, ip, sock, t_state, t_any;
	struct tls *tls;
	bool tls_up;
	/* the answer */
	char *head;
	size_t head_len, head_cap;
	long code;
	int64_t clen, got;
	bool chunked, gzip, had_body;
	int chunk_state;                /* 0 size line, 1 data, 2 CRLF after data, 3 trailers */
	int64_t chunk_left;
	char chunk_line[32];
	int chunk_line_n;
	z_stream z;
	bool z_on;
	char *location, *realm;
};

static struct hf *fetches;
static uint8_t *rbuf;

/* ms since t; t may be a moment later than a caller's "now" (tls_pump stamps as it goes) */
static uint32_t elapsed(uint32_t t)
{
	int32_t d = (int32_t)(nsb_ms() - t);
	return d < 0 ? 0 : (uint32_t)d;
}

/* ---- the name cache ----------------------------------------------------------------------------------------- */

static struct { char host[64]; uint32_t ip, at; } dns[16];
static int dns_next;

static bool dns_get(const char *h, uint32_t *ip)
{
	for (int i = 0; i < 16; i++)
		if (dns[i].ip && !strcasecmp(dns[i].host, h) && nsb_ms() - dns[i].at < 10 * 60 * 1000) {
			*ip = dns[i].ip;
			return true;
		}
	return false;
}

static void dns_put(const char *h, uint32_t ip)
{
	if (strlen(h) >= sizeof dns[0].host)
		return;
	strcpy(dns[dns_next].host, h);
	dns[dns_next].ip = ip;
	dns[dns_next].at = nsb_ms();
	dns_next = (dns_next + 1) % 16;
}

static bool dotted(const char *h, uint32_t *ip)
{
	uint32_t v = 0;
	for (int n = 0; n < 4; n++) {
		uint32_t part = 0;
		if (*h < '0' || *h > '9') return false;
		while (*h >= '0' && *h <= '9') part = part * 10 + (uint32_t)(*h++ - '0');
		if (part > 255) return false;
		v = v << 8 | part;
		if (n < 3 && *h++ != '.') return false;
	}
	if (*h) return false;
	*ip = v;
	return true;
}

/* ---- callbacks to NetSurf --------------------------------------------------------------------------------- */

static void send_msg(struct hf *f, fetch_msg *m)
{
	f->in_cb = true;
	fetch_send_callback(m, f->handle);
	f->in_cb = false;
}

static void close_conn(struct hf *f)
{
	if (f->sock) {
		nsb_ask(NSB_ASK_CLOSE, f->sock, 0, 0, 0, 0);
		f->sock = 0;
	}
}

/* the fetch is over: the message (if any), then out of NetSurf's queues and freed */
static void finish(struct hf *f, fetch_msg *m)
{
	if (f->finished)
		return;
	f->finished = true;
	close_conn(f);
	if (m && !f->aborted)
		send_msg(f, m);
	f->st = S_DONE;
}

static void fail(struct hf *f, const char *why)
{
	fetch_msg m;
	m.type = FETCH_ERROR;
	m.data.error = why;
	finish(f, &m);
}

/* ---- TLS --------------------------------------------------------------------------------------------- */

/* the X.509 engine BearSSL is given: the minimal engine's checks, with the chain's certificates kept for
   NetSurf (FETCH_CERTS: page information, the privacy error page); for a site whose certificate the owner
   chose to accept, a chain that is not trusted, out of date or for another name is taken anyway */
static const br_x509_class wrap_vtable;
static struct tls *tls_of_vt(const br_x509_class **ctx)
{
	return (struct tls *)((char *)ctx - offsetof(struct tls, wrap_vt));
}
static void iv_start_chain(const br_x509_class **c, const char *name)
{
	struct tls *t = tls_of_vt(c);
	for (int i = 0; i < t->ncert; i++) {
		free(t->der[i]);
		t->der[i] = NULL;
	}
	t->ncert = 0;
	t->cur = -1;
	t->xc.vtable->start_chain(&t->xc.vtable, name);
}
static void iv_start_cert(const br_x509_class **c, uint32_t len)
{
	struct tls *t = tls_of_vt(c);
	t->cur = -1;
	if (t->ncert < TLS_KEEP && len <= TLS_KEEP_MAX) {
		t->der[t->ncert] = malloc(len ? len : 1);
		if (t->der[t->ncert]) {
			t->der_len[t->ncert] = 0;
			t->der_cap[t->ncert] = len;
			t->cur = t->ncert++;
		}
	}
	t->xc.vtable->start_cert(&t->xc.vtable, len);
}
static void iv_append(const br_x509_class **c, const unsigned char *b, size_t len)
{
	struct tls *t = tls_of_vt(c);
	if (t->cur >= 0) {
		size_t room = t->der_cap[t->cur] - t->der_len[t->cur];
		size_t n = len < room ? len : room;
		memcpy(t->der[t->cur] + t->der_len[t->cur], b, n);
		t->der_len[t->cur] += (uint32_t)n;
	}
	t->xc.vtable->append(&t->xc.vtable, b, len);
}
static void iv_end_cert(const br_x509_class **c)
{
	struct tls *t = tls_of_vt(c);
	t->xc.vtable->end_cert(&t->xc.vtable);
}
static unsigned iv_end_chain(const br_x509_class **c)
{
	struct tls *t = tls_of_vt(c);
	unsigned r = t->xc.vtable->end_chain(&t->xc.vtable);
	t->x509_err = r;
	if (t->insecure && (r == BR_ERR_X509_NOT_TRUSTED || r == BR_ERR_X509_EXPIRED || r == BR_ERR_X509_BAD_SERVER_NAME))
		return 0;
	return r;
}
static const br_x509_pkey *iv_get_pkey(const br_x509_class *const *c, unsigned *usages)
{
	struct tls *t = tls_of_vt((const br_x509_class **)c);
	const br_x509_pkey *k = t->xc.vtable->get_pkey(&t->xc.vtable, usages);
	if (!k && t->insecure) {
		/* An accepted site: NOT_TRUSTED and BAD_SERVER_NAME come after the minimal engine has read the
		   leaf's key, but EXPIRED (the validity dates come before the key in a certificate) stops it
		   first. The leaf is kept whole (iv_append), so its key is decoded here without the checks. */
		if (t->xc.pkey.key_type) {
			k = &t->xc.pkey;
			if (usages)
				*usages = t->xc.key_usages;
		} else if (t->ncert > 0 && t->der[0] && t->der_len[0] == t->der_cap[0]) {
			br_x509_decoder_init(&t->dc, 0, 0);
			br_x509_decoder_push(&t->dc, t->der[0], t->der_len[0]);
			k = br_x509_decoder_get_pkey(&t->dc);
			if (k && usages)
				*usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
		}
	}
	return k;
}
static const br_x509_class wrap_vtable = {
	sizeof(struct tls), iv_start_chain, iv_start_cert, iv_append, iv_end_cert, iv_end_chain, iv_get_pkey
};

static void unix_to_x509(uint32_t t, uint32_t *days, uint32_t *secs)
{
	*days = t / 86400u + 719528u;    /* days from 1 January 0000 (proleptic Gregorian) to 1970 */
	*secs = t % 86400u;
}

static bool tls_start(struct hf *f)
{
	struct tls *t = malloc(sizeof *t);
	uint32_t days, secs, now = nsb_unix_time();
	if (!t)
		return false;
	memset(t, 0, offsetof(struct tls, buf));
	f->tls = t;
	br_ssl_client_init_full(&t->sc, &t->xc, nsb_tas, nsb_tas_n);
	/* the Mac's clock may be wrong (1993 in an emulator, or never set): no earlier than the build */
	if (now < nsb_build_time)
		now = nsb_build_time;
	unix_to_x509(now, &days, &secs);
	br_x509_minimal_set_time(&t->xc, days, secs);
	t->insecure = urldb_get_cert_permissions(f->url);
	t->wrap_vt = &wrap_vtable;
	t->cur = -1;
	br_ssl_engine_set_x509(&t->sc.eng, &t->wrap_vt);
	br_ssl_engine_set_buffer(&t->sc.eng, t->buf, sizeof t->buf, 1);
	{
		uint32_t seed[12];
		uint64_t m = nsb_micros();
		for (int i = 0; i < 10; i++)
			seed[i] = nsb_ask(NSB_ASK_RANDOM, 0, 0, 0, 0, 0) ^ (uint32_t)(m >> (i & 7)) ^ (uint32_t)i * 0x9E3779B9u;
		seed[10] = (uint32_t)m;
		seed[11] = (uint32_t)(m >> 32) ^ (uint32_t)(uintptr_t)f;
		br_ssl_engine_inject_entropy(&t->sc.eng, seed, sizeof seed);
	}
	if (!br_ssl_client_reset(&t->sc, f->host, 0))
		return false;
	return true;
}

/* move bytes between BearSSL and the connection; false: the connection failed or TLS closed */
static bool tls_pump(struct hf *f)
{
	br_ssl_engine_context *e = &f->tls->sc.eng;
	struct A68AskBox *box = nsb_box();
	for (int rounds = 0; rounds < 16; rounds++) {
		unsigned st = br_ssl_engine_current_state(e);
		bool moved = false;
		if (st & BR_SSL_CLOSED)
			return false;
		if (st & BR_SSL_SENDREC) {
			size_t len;
			unsigned char *b = br_ssl_engine_sendrec_buf(e, &len);
			uint32_t n;
			if (len > sizeof box->data) len = sizeof box->data;
			memcpy(box->data, b, len);
			n = nsb_ask(NSB_ASK_SEND, f->sock, (uint32_t)len, 0, 0, 0);
			if (n == NSB_NET_ERR)
				return false;
			if (n) {
				br_ssl_engine_sendrec_ack(e, n);
				moved = true;
				f->t_any = nsb_ms();
			}
		}
		st = br_ssl_engine_current_state(e);
		if (st & BR_SSL_RECVREC) {
			size_t len;
			unsigned char *b = br_ssl_engine_recvrec_buf(e, &len);
			uint32_t n;
			if (len > sizeof box->data) len = sizeof box->data;
			n = nsb_ask(NSB_ASK_RECV, f->sock, (uint32_t)len, 0, 0, 0);
			if (n == NSB_NET_ERR)
				return false;
			if (n == NSB_NET_EOF) {
				br_ssl_engine_close(e);
				return false;
			}
			if (n) {
				memcpy(b, box->data, n);
				br_ssl_engine_recvrec_ack(e, n);
				moved = true;
				f->t_any = nsb_ms();
			}
		}
		if (!moved)
			break;
	}
	return true;
}

static void tls_free(struct tls *t)
{
	if (!t)
		return;
	for (int i = 0; i < t->ncert; i++)
		free(t->der[i]);
	free(t);
}

/* the chain to NetSurf (FETCH_CERTS), with what was wrong with it: x509 error err (0: nothing) */
static void send_certs(struct hf *f, unsigned err)
{
	struct tls *t = f->tls;
	struct cert_chain *chain;
	fetch_msg m;
	int n = t->ncert ? t->ncert : 1;
	if (cert_chain_alloc((size_t)n, &chain) != NSERROR_OK)
		return;
	for (int i = 0; i < n; i++) {
		chain->certs[i].err = SSL_CERT_ERR_OK;
		if (i < t->ncert && t->der[i] && t->der_len[i] == t->der_cap[i]) {
			chain->certs[i].der = t->der[i];        /* handed over: cert_chain_free frees it */
			chain->certs[i].der_length = t->der_len[i];
			t->der[i] = NULL;
		}
	}
	switch (err) {
	case 0:
		break;
	case BR_ERR_X509_NOT_TRUSTED:
		chain->certs[n - 1].err = n == 1 ? SSL_CERT_ERR_SELF_SIGNED : SSL_CERT_ERR_BAD_ISSUER;
		break;
	case BR_ERR_X509_EXPIRED:
		chain->certs[0].err = SSL_CERT_ERR_TOO_OLD;
		break;
	case BR_ERR_X509_BAD_SERVER_NAME:
		chain->certs[0].err = SSL_CERT_ERR_HOSTNAME_MISMATCH;
		break;
	case BR_ERR_X509_BAD_SIGNATURE:
		chain->certs[0].err = SSL_CERT_ERR_BAD_SIG;
		break;
	default:
		chain->certs[0].err = SSL_CERT_ERR_UNKNOWN;
		break;
	}
	m.type = FETCH_CERTS;
	m.data.chain = chain;
	send_msg(f, &m);
	cert_chain_free(chain);
	for (int i = 0; i < t->ncert; i++) {
		free(t->der[i]);
		t->der[i] = NULL;
	}
	t->ncert = 0;
}

static const char *tls_error_text(int err)
{
	switch (err) {
	case BR_ERR_X509_NOT_TRUSTED: return "The site's certificate is not from an authority Aurora68 Browser knows.";
	case BR_ERR_X509_EXPIRED: return "The site's certificate is out of date (or the Mac's clock is wrong).";
	case BR_ERR_X509_BAD_SERVER_NAME: return "The site's certificate is for another name.";
	default: return NULL;
	}
}

/* ---- the request ------------------------------------------------------------------------------------------ */

static void add(char **p, size_t *len, size_t *cap, const char *s, size_t n)
{
	if (!*p) return;
	if (*len + n + 1 > *cap) {
		size_t c = (*cap + n) * 2;
		char *q = realloc(*p, c);
		if (!q) { free(*p); *p = NULL; return; }
		*p = q;
		*cap = c;
	}
	memcpy(*p + *len, s, n);
	*len += n;
	(*p)[*len] = 0;
}
#define ADDS(s) add(&r, &len, &cap, (s), strlen(s))

static bool has_header(const char **headers, const char *name)
{
	size_t n = strlen(name);
	for (int i = 0; headers && headers[i]; i++)
		if (!strncasecmp(headers[i], name, n) && headers[i][n] == ':')
			return true;
	return false;
}

static char *build_request(struct hf *f, const char *post_urlenc, const struct fetch_multipart_data *mp,
			   const char **headers, size_t *out_len)
{
	size_t len = 0, cap = 1024;
	char *r = malloc(cap), *path = NULL, *tmp;
	size_t plen;
	char line[160];
	const char *body = NULL;
	char *mbody = NULL;
	size_t body_len = 0;
	if (!r) return NULL;
	r[0] = 0;
	if (nsurl_get(f->url, NSURL_PATH | NSURL_QUERY, &path, &plen) != NSERROR_OK || !path)
		path = strdup("/");
	ADDS(post_urlenc || mp ? "POST " : "GET ");
	ADDS(path && *path ? path : "/");
	free(path);
	ADDS(" HTTP/1.1\r\nHost: ");
	ADDS(f->host);
	if ((f->https && f->port != 443) || (!f->https && f->port != 80)) {
		snprintf(line, sizeof line, ":%d", f->port);
		ADDS(line);
	}
	ADDS("\r\nUser-Agent: ");
	ADDS(user_agent_string());
	ADDS("\r\n");
	if (!has_header(headers, "Accept"))
		ADDS("Accept: text/html,application/xhtml+xml,image/png,image/gif,image/jpeg,*/*;q=0.8\r\n");
	if (!has_header(headers, "Accept-Language") && nsoption_charp(accept_language)) {
		ADDS("Accept-Language: ");
		ADDS(nsoption_charp(accept_language));
		ADDS("\r\n");
	}
	ADDS("Accept-Encoding: gzip\r\nConnection: close\r\n");
	tmp = urldb_get_cookie(f->url, true);
	if (tmp) {
		ADDS("Cookie: ");
		ADDS(tmp);
		ADDS("\r\n");
		free(tmp);
	}
	{
		const char *auth = urldb_get_auth_details(f->url, NULL);
		if (auth) {
			uint8_t *enc = NULL;
			size_t enc_len = 0;
			if (nsu_base64_encode((const uint8_t *)auth, strlen(auth), &enc, &enc_len) == NSUERROR_OK && enc) {
				ADDS("Authorization: Basic ");
				add(&r, &len, &cap, (const char *)enc, enc_len);
				ADDS("\r\n");
				free(enc);
			}
		}
	}
	for (int i = 0; headers && headers[i]; i++) {
		ADDS(headers[i]);
		ADDS("\r\n");
	}
	if (post_urlenc) {
		body = post_urlenc;
		body_len = strlen(post_urlenc);
		ADDS("Content-Type: application/x-www-form-urlencoded\r\n");
	} else if (mp) {
		/* multipart: names and values (a file field sends its name only: there is no file chooser) */
		size_t ml = 0, mc = 256;
		const char *bnd = "----Aurora68BrowserFormBoundary";
		char *m = malloc(mc);
		if (m) {
			m[0] = 0;
			for (const struct fetch_multipart_data *d = mp; d; d = d->next) {
				add(&m, &ml, &mc, "--", 2);
				add(&m, &ml, &mc, bnd, strlen(bnd));
				add(&m, &ml, &mc, "\r\nContent-Disposition: form-data; name=\"", 40);
				add(&m, &ml, &mc, d->name, strlen(d->name));
				if (d->file) {
					add(&m, &ml, &mc, "\"; filename=\"", 13);
					add(&m, &ml, &mc, d->value, strlen(d->value));
					add(&m, &ml, &mc, "\"\r\nContent-Type: application/octet-stream\r\n\r\n", 46);
				} else {
					add(&m, &ml, &mc, "\"\r\n\r\n", 5);
					add(&m, &ml, &mc, d->value, strlen(d->value));
				}
				add(&m, &ml, &mc, "\r\n", 2);
			}
			add(&m, &ml, &mc, "--", 2);
			add(&m, &ml, &mc, bnd, strlen(bnd));
			add(&m, &ml, &mc, "--\r\n", 4);
		}
		mbody = m;
		body = m;
		body_len = m ? ml : 0;
		ADDS("Content-Type: multipart/form-data; boundary=");
		ADDS(bnd);
		ADDS("\r\n");
	}
	if (body) {
		snprintf(line, sizeof line, "Content-Length: %lu\r\n", (unsigned long)body_len);
		ADDS(line);
	}
	ADDS("\r\n");
	if (body)
		add(&r, &len, &cap, body, body_len);
	free(mbody);
	*out_len = len;
	return r;
}

/* ---- NetSurf's fetcher operations --------------------------------------------------------------------- */

static bool op_initialise(lwc_string *scheme) { (void)scheme; return true; }
static void op_finalise(lwc_string *scheme) { (void)scheme; }
static bool op_acceptable(const struct nsurl *url) { (void)url; return true; }

static void *op_setup(struct fetch *parent, struct nsurl *url, bool only_2xx, bool downgrade_tls,
		      const char *post_urlenc, const struct fetch_multipart_data *mp, const char **headers)
{
	struct hf *f = calloc(1, sizeof *f);
	lwc_string *scheme, *host;
	char *port;
	(void)downgrade_tls;
	if (!f)
		return NULL;
	f->handle = parent;
	f->url = nsurl_ref(url);
	f->only_2xx = only_2xx;
	scheme = nsurl_get_component(url, NSURL_SCHEME);
	f->https = scheme && (lwc_string_length(scheme) == 5);
	if (scheme) lwc_string_unref(scheme);
	host = nsurl_get_component(url, NSURL_HOST);
	f->host = strdup(host ? lwc_string_data(host) : "");
	if (host) lwc_string_unref(host);
	f->port = f->https ? 443 : 80;
	{
		lwc_string *p = nsurl_get_component(url, NSURL_PORT);
		if (p) {
			f->port = atoi(lwc_string_data(p));
			lwc_string_unref(p);
		}
	}
	(void)port;
	f->req = build_request(f, post_urlenc, mp, headers, &f->req_len);
	f->clen = -1;
	if (!f->host || !f->req) {
		nsurl_unref(f->url);
		free(f->host);
		free(f->req);
		free(f);
		return NULL;
	}
	return f;
}

static bool op_start(void *vf)
{
	struct hf *f = vf;
	f->next = fetches;
	fetches = f;
	f->st = S_RESOLVE;
	f->t_state = f->t_any = nsb_ms();
	return true;
}

static void op_abort(void *vf)
{
	struct hf *f = vf;
	f->aborted = true;
	close_conn(f);
	if (!f->in_cb) {
		/* not inside a callback of ours: take it out now */
		struct hf **pp;
		for (pp = &fetches; *pp; pp = &(*pp)->next)
			if (*pp == f) { *pp = f->next; break; }
		fetch_remove_from_queues(f->handle);
		fetch_free(f->handle);
	}
}

static void op_free(void *vf)
{
	struct hf *f = vf;
	close_conn(f);
	nsurl_unref(f->url);
	free(f->host);
	free(f->req);
	free(f->head);
	tls_free(f->tls);
	free(f->location);
	free(f->realm);
	if (f->z_on)
		inflateEnd(&f->z);
	free(f);
}

/* ---- the answer ------------------------------------------------------------------------------------------- */

static voidpf z_alloc(voidpf opaque, uInt items, uInt size)
{
	(void)opaque;
	return calloc(items, size);
}

static void z_free(voidpf opaque, voidpf p)
{
	(void)opaque;
	free(p);
}

static void body_out(struct hf *f, const uint8_t *b, size_t n)
{
	fetch_msg m;
	if (!n || f->aborted)
		return;
	f->had_body = true;
	m.type = FETCH_DATA;
	if (f->gzip) {
		uint8_t out[8192];
		if (!f->z_on) {
			memset(&f->z, 0, sizeof f->z);
			f->z.zalloc = z_alloc;      /* zlib is built Z_SOLO: it has no allocator of its own */
			f->z.zfree = z_free;
			if (inflateInit2(&f->z, 16 + MAX_WBITS) != Z_OK) { fail(f, "The page's compression is broken."); return; }
			f->z_on = true;
		}
		f->z.next_in = (Bytef *)b;
		f->z.avail_in = (uInt)n;
		while (f->z.avail_in && !f->aborted && !f->finished) {
			int r;
			f->z.next_out = out;
			f->z.avail_out = sizeof out;
			r = inflate(&f->z, Z_NO_FLUSH);
			if (r != Z_OK && r != Z_STREAM_END && r != Z_BUF_ERROR) { fail(f, "The page's compression is broken."); return; }
			if (sizeof out - f->z.avail_out) {
				m.data.header_or_data.buf = out;
				m.data.header_or_data.len = sizeof out - f->z.avail_out;
				send_msg(f, &m);
			}
			if (r == Z_STREAM_END || (r == Z_BUF_ERROR && f->z.avail_out))
				break;
		}
		return;
	}
	m.data.header_or_data.buf = b;
	m.data.header_or_data.len = n;
	send_msg(f, &m);
}

static void done_ok(struct hf *f)
{
	fetch_msg m;
	m.type = FETCH_FINISHED;
	finish(f, &m);
}

/* the head is in: status, headers to NetSurf, then redirect, not-modified, authentication, errors */
static bool head_in(struct hf *f)
{
	char *p = f->head, *end = f->head + f->head_len, *line;
	fetch_msg m;
	f->code = 0;
	if (strncmp(p, "HTTP/", 5)) {
		fail(f, "The server's answer is not HTTP.");
		return false;
	}
	while (p < end && *p != ' ') p++;
	f->code = strtol(p, NULL, 10);
	fetch_set_http_code(f->handle, f->code);
	while (p < end && *p != '\n') p++;
	p++;
	while (p < end) {
		char *eol = memchr(p, '\n', (size_t)(end - p));
		size_t l;
		if (!eol) eol = end;
		l = (size_t)(eol - p);
		if (l && p[l - 1] == '\r') l--;
		if (!l) break;
		line = p;
		line[l] = 0;
		m.type = FETCH_HEADER;
		m.data.header_or_data.buf = (const uint8_t *)line;
		m.data.header_or_data.len = l;
		send_msg(f, &m);
		if (f->aborted) return false;
		{
			char *v = strchr(line, ':');
			if (v) {
				size_t nl = (size_t)(v - line);
				v++;
				while (*v == ' ' || *v == '\t') v++;
				if (nl == 8 && !strncasecmp(line, "Location", 8)) {
					free(f->location);
					f->location = strdup(v);
				} else if (nl == 14 && !strncasecmp(line, "Content-Length", 14)) {
					f->clen = strtoll(v, NULL, 10);
				} else if (nl == 17 && !strncasecmp(line, "Transfer-Encoding", 17)) {
					if (strstr(v, "chunked") || strstr(v, "Chunked")) f->chunked = true;
				} else if (nl == 16 && !strncasecmp(line, "Content-Encoding", 16)) {
					if (!strncasecmp(v, "gzip", 4) || !strncasecmp(v, "x-gzip", 6)) f->gzip = true;
				} else if (nl == 10 && !strncasecmp(line, "Set-Cookie", 10)) {
					fetch_set_cookie(f->handle, v);
				} else if (nl == 16 && !strncasecmp(line, "WWW-Authenticate", 16)) {
					char *r = strstr(v, "realm=");
					if (r) {
						char *e;
						r += 6;
						if (*r == '"') r++;
						e = r;
						while (*e && *e != '"' && *e != ',') e++;
						free(f->realm);
						f->realm = strndup(r, (size_t)(e - r));
					}
				}
			}
		}
		p = eol + 1;
	}
	if (f->code == 304) {
		m.type = FETCH_NOTMODIFIED;
		finish(f, &m);
		return false;
	}
	if (f->code >= 300 && f->code < 400 && f->location) {
		m.type = FETCH_REDIRECT;
		m.data.redirect = f->location;
		finish(f, &m);
		return false;
	}
	if (f->code == 401) {
		m.type = FETCH_AUTH;
		m.data.auth.realm = f->realm ? f->realm : "";
		finish(f, &m);
		return false;
	}
	if (f->only_2xx && (f->code < 200 || f->code > 299)) {
		m.type = FETCH_ERROR;
		m.data.error = messages_get("Not2xx");
		finish(f, &m);
		return false;
	}
	return true;
}

/* bytes of the answer, as they come */
static void answer_bytes(struct hf *f, const uint8_t *b, size_t n)
{
	while (n && !f->finished && !f->aborted) {
		if (f->st == S_HEAD) {
			/* collect the head up to the empty line */
			size_t i;
			for (i = 0; i < n; i++) {
				if (f->head_len + 2 > f->head_cap) {
					size_t c = f->head_cap ? f->head_cap * 2 : 2048;
					char *q;
					if (c > 256 * 1024) { fail(f, "The server's answer's head is too long."); return; }
					q = realloc(f->head, c);
					if (!q) { fail(f, "Out of memory."); return; }
					f->head = q;
					f->head_cap = c;
				}
				f->head[f->head_len++] = (char)b[i];
				f->head[f->head_len] = 0;
				if (f->head_len >= 2 && f->head[f->head_len - 1] == '\n' &&
				    (f->head[f->head_len - 2] == '\n' ||
				     (f->head_len >= 4 && f->head[f->head_len - 2] == '\r' && f->head[f->head_len - 3] == '\n'))) {
					i++;
					break;
				}
			}
			b += i;
			n -= i;
			if (f->head_len && f->head[f->head_len - 1] == '\n' &&
			    (f->head_len >= 2 && (f->head[f->head_len - 2] == '\n' ||
						  (f->head_len >= 4 && f->head[f->head_len - 3] == '\n')))) {
				long code = strtol(f->head + (f->head_len > 9 ? 9 : 0), NULL, 10);
				if (code >= 100 && code < 200) {        /* 100 Continue and friends: another head follows */
					f->head_len = 0;
					continue;
				}
				if (!head_in(f))
					return;
				f->st = S_BODY;
				if (f->clen == 0 && !f->chunked) {
					done_ok(f);
					return;
				}
			}
			continue;
		}
		/* the body */
		if (!f->chunked) {
			size_t take = n;
			if (f->clen >= 0 && (int64_t)take > f->clen - f->got)
				take = (size_t)(f->clen - f->got);
			body_out(f, b, take);
			f->got += (int64_t)take;
			b += take;
			n -= take;
			if (f->clen >= 0 && f->got >= f->clen) {
				done_ok(f);
				return;
			}
			continue;
		}
		switch (f->chunk_state) {
		case 0:                                 /* the size line */
		case 3:                                 /* trailers after the last chunk: to the empty line */
			while (n) {
				char c = (char)*b++;
				n--;
				if (c == '\n') {
					f->chunk_line[f->chunk_line_n] = 0;
					if (f->chunk_state == 3) {
						if (f->chunk_line_n == 0 || (f->chunk_line_n == 1 && f->chunk_line[0] == '\r')) {
							done_ok(f);
							return;
						}
						f->chunk_line_n = 0;
						continue;
					}
					f->chunk_left = strtoll(f->chunk_line, NULL, 16);
					f->chunk_line_n = 0;
					f->chunk_state = f->chunk_left ? 1 : 3;
					break;
				}
				if (f->chunk_line_n < (int)sizeof f->chunk_line - 1)
					f->chunk_line[f->chunk_line_n++] = c;
			}
			break;
		case 1: {
			size_t take = n;
			if ((int64_t)take > f->chunk_left) take = (size_t)f->chunk_left;
			body_out(f, b, take);
			f->chunk_left -= (int64_t)take;
			b += take;
			n -= take;
			if (!f->chunk_left)
				f->chunk_state = 2;
			break;
		}
		case 2:                                 /* the CRLF after a chunk's data */
			if (*b == '\n')
				f->chunk_state = 0;
			b++;
			n--;
			break;
		}
	}
}

/* the connection ended: what that means for the answer */
static void answer_end(struct hf *f)
{
	if (f->finished || f->aborted)
		return;
	if (f->st == S_BODY && !f->chunked && f->clen < 0) {
		done_ok(f);                             /* to the end of the connection: all of it */
		return;
	}
	if (f->st == S_BODY && f->had_body && f->chunked) {
		done_ok(f);                             /* a chunked answer without its last chunk: what came is kept */
		return;
	}
	if (f->st == S_HEAD && f->head_len == 0)
		fail(f, "The server closed the connection without answering.");
	else
		fail(f, "The connection ended before the page did.");
}

/* ---- the work, a step at a time --------------------------------------------------------------------- */

static void step(struct hf *f)
{
	struct A68AskBox *box = nsb_box();
	uint32_t now = nsb_ms();
	switch (f->st) {
	case S_RESOLVE:
		if (!f->token) {
			if (dotted(f->host, &f->ip) || dns_get(f->host, &f->ip)) {
				f->st = S_CONNECT;
				break;
			}
			strncpy(box->path, f->host, sizeof box->path - 1);
			box->path[sizeof box->path - 1] = 0;
			f->token = nsb_ask(NSB_ASK_RESOLVE, 0, 0, 0, 0, 0);
			if (!f->token) {
				fail(f, "The Macintosh has no network (MacTCP or Riptide), or it is not ready.");
				return;
			}
			f->t_state = now;
			return;
		} else {
			uint32_t r = nsb_ask(NSB_ASK_RESOLVED, f->token, 0, 0, 0, 0);
			if (r == 0) {
				if (elapsed(f->t_state) > CONNECT_MS) fail(f, "The site's name could not be found (no answer).");
				return;
			}
			if (r != 1) {
				char msg[200];
				snprintf(msg, sizeof msg, "The site's name, %s, could not be found.", f->host);
				fail(f, msg);
				return;
			}
			f->ip = (uint32_t)box->value;
			dns_put(f->host, f->ip);
			f->st = S_CONNECT;
		}
		/* fall through */
	case S_CONNECT:
		if (!f->sock) {
			f->sock = nsb_ask(NSB_ASK_OPEN, f->ip, (uint32_t)f->port, 0, 0, 0);
			if (!f->sock) {
				/* all the Mac's connections are in use: try again on the next poll */
				if (elapsed(f->t_state) > CONNECT_MS) fail(f, "The Macintosh could not open a connection.");
				return;
			}
			f->t_state = now;
		}
		{
			uint32_t s = nsb_ask(NSB_ASK_STATE, f->sock, 0, 0, 0, 0);
			if (s == NSB_NET_CONNECTING) {
				if (elapsed(f->t_state) > CONNECT_MS) fail(f, "The site did not answer (connection timed out).");
				return;
			}
			if (s != NSB_NET_OPEN) {
				fail(f, "The site refused the connection.");
				return;
			}
		}
		if (f->https && !tls_start(f)) {
			fail(f, "TLS could not start (out of memory).");
			return;
		}
		f->st = S_SEND;
		f->t_state = f->t_any = now;
		/* fall through */
	case S_SEND:
		if (f->https) {
			br_ssl_engine_context *e = &f->tls->sc.eng;
			if (!tls_pump(f))
				goto tls_failed;
			if (!f->tls_up && (br_ssl_engine_current_state(e) & BR_SSL_SENDAPP)) {
				f->tls_up = true;
				send_certs(f, f->tls->insecure ? f->tls->x509_err : 0);
				if (f->aborted)
					return;
			}
			while (f->req_sent < f->req_len && (br_ssl_engine_current_state(e) & BR_SSL_SENDAPP)) {
				size_t len;
				unsigned char *b = br_ssl_engine_sendapp_buf(e, &len);
				if (len > f->req_len - f->req_sent) len = f->req_len - f->req_sent;
				memcpy(b, f->req + f->req_sent, len);
				br_ssl_engine_sendapp_ack(e, len);
				f->req_sent += len;
				if (f->req_sent == f->req_len)
					br_ssl_engine_flush(e, 0);
				if (!tls_pump(f))
					goto tls_failed;
			}
		} else {
			while (f->req_sent < f->req_len) {
				size_t len = f->req_len - f->req_sent;
				uint32_t n;
				if (len > sizeof box->data) len = sizeof box->data;
				memcpy(box->data, f->req + f->req_sent, len);
				n = nsb_ask(NSB_ASK_SEND, f->sock, (uint32_t)len, 0, 0, 0);
				if (n == NSB_NET_ERR) { fail(f, "The connection failed while sending."); return; }
				if (!n) break;
				f->req_sent += n;
				f->t_any = now;
			}
		}
		if (f->req_sent < f->req_len) {
			if (elapsed(f->t_any) > IDLE_MS) fail(f, "The site stopped answering.");
			return;
		}
		f->st = S_HEAD;
		/* fall through */
	case S_HEAD:
	case S_BODY:
		for (int rounds = 0; rounds < 8 && !f->finished && !f->aborted; rounds++) {
			if (f->https) {
				br_ssl_engine_context *e = &f->tls->sc.eng;
				size_t len;
				unsigned char *b;
				bool alive = tls_pump(f);
				if (br_ssl_engine_current_state(e) & BR_SSL_RECVAPP) {
					b = br_ssl_engine_recvapp_buf(e, &len);
					memcpy(rbuf, b, len);
					br_ssl_engine_recvapp_ack(e, len);
					answer_bytes(f, rbuf, len);
					continue;
				}
				if (!alive) {
					int err = br_ssl_engine_last_error(e);
					if (err == BR_ERR_OK || err == BR_ERR_IO || f->st == S_BODY) {
						answer_end(f);     /* closed (cleanly or by the server dropping it) */
						return;
					}
					goto tls_failed;
				}
				break;
			} else {
				uint32_t n = nsb_ask(NSB_ASK_RECV, f->sock, RECV_MAX, 0, 0, 0);
				if (n == NSB_NET_EOF || n == NSB_NET_ERR) {
					answer_end(f);
					return;
				}
				if (!n)
					break;
				memcpy(rbuf, box->data, n);
				f->t_any = now;
				answer_bytes(f, rbuf, n);
			}
		}
		if (!f->finished && !f->aborted && elapsed(f->t_any) > IDLE_MS)
			fail(f, "The site stopped answering.");
		return;
	case S_DONE:
		return;
	}
	return;
tls_failed:
	{
		int err = br_ssl_engine_last_error(&f->tls->sc.eng);
		const char *why = tls_error_text(err);
		if (why && !f->tls->insecure) {
			fetch_msg m;
			nsb_log("browser: %s: TLS certificate error %d", f->host, err);
			send_certs(f, (unsigned)err);
			m.type = FETCH_CERT_ERR;
			m.data.chain = NULL;
			finish(f, &m);
			return;
		}
		{
			char msg[160];
			snprintf(msg, sizeof msg, "The secure connection failed (TLS error %d).", err);
			nsb_log("browser: %s: TLS error %d", f->host, err);
			fail(f, msg);
		}
	}
}

static void op_poll(lwc_string *scheme)
{
	struct hf **pp, *f;
	(void)scheme;
	if (!rbuf) {
		rbuf = malloc(RECV_MAX > 32768 ? RECV_MAX : 32768);
		if (!rbuf) return;
	}
	for (pp = &fetches; (f = *pp) != NULL;) {
		bool https = f->https;
		/* each fetch moves at most one https and one http connection along per poll for its scheme */
		if ((scheme && (lwc_string_length(scheme) == 5) != https)) {
			pp = &f->next;
			continue;
		}
		if (!f->finished && !f->aborted)
			step(f);
		if (f->finished || f->aborted) {
			/* NetSurf may have started fetches inside step's callbacks (a redirect does): they went in at the
			   head of the list, so find f again rather than trust pp */
			struct hf **q;
			for (q = &fetches; *q && *q != f; q = &(*q)->next)
				;
			if (*q)
				*q = f->next;
			fetch_remove_from_queues(f->handle);
			fetch_free(f->handle);
			pp = &fetches;              /* start again: the list changed; finished fetches are gone */
			continue;
		}
		pp = &f->next;
	}
}

static const struct fetcher_operation_table ops = {
	.initialise = op_initialise,
	.acceptable = op_acceptable,
	.setup = op_setup,
	.start = op_start,
	.abort = op_abort,
	.free = op_free,
	.poll = op_poll,
	.finalise = op_finalise,
};

/* main.c's init calls this after netsurf_init (engine/shadow/content/fetchers/curl.h) */
nserror fetch_curl_register(void)
{
	lwc_string *http, *https;
	nserror e;
	if (lwc_intern_string("http", 4, &http) != lwc_error_ok)
		return NSERROR_NOMEM;
	if (lwc_intern_string("https", 5, &https) != lwc_error_ok)
		return NSERROR_NOMEM;
	e = fetcher_add(http, &ops);
	if (e == NSERROR_OK)
		e = fetcher_add(https, &ops);
	return e;
}

void nsb_http_shutdown(void)
{
	for (struct hf *f = fetches; f; f = f->next)
		close_conn(f);
}
