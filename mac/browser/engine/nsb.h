/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/nsb.h - what Aurora68 Browser's Mac front end and its engine (NetSurf, built for the ARM and
 * for the 68k) share: the selectors of the engine's one entry point, the frame record the Mac fills in and the
 * engine answers in, and the asks the engine makes of the Mac besides the SDK's C library's (files, memory).
 *
 * Every field is 32 bits (or bytes): the 68k and the big-endian ARM read the same record. Pointers to Mac memory
 * are Mac addresses (nsb_addr), turned into the engine's pointers by its env's mac_ptr.
 */
#ifndef NSB_H
#define NSB_H

#if defined(__aarch64__) || defined(__LP64__)
typedef unsigned int nsb_u32;
typedef int nsb_s32;
#else
typedef unsigned long nsb_u32;
typedef long nsb_s32;
#endif
typedef nsb_u32 nsb_addr;

#define NSB_VERSION 1

/* the selectors of a68_main (engine/main.c) */
enum {
	NSB_INIT = 1,           /* a0: the frame record, a1: the resource pack (fonts, style sheets, messages), a2: its size */
	NSB_FRAME = 2,          /* a0: the frame record: input in, picture and state out */
	NSB_QUIT = 3,           /* the engine closes its connections and frees what it can */
	NSB_PING = 4            /* answers NSB_VERSION: the image is there and its version is this */
};

/* input events */
enum {
	NSB_EV_DOWN = 1,        /* mouse button down at x, y (view coordinates); key: click count (1, 2, 3) */
	NSB_EV_UP = 2,          /* mouse button up at x, y */
	NSB_EV_MOVE = 3,        /* the pointer at x, y, button held or not (mods bit 8) */
	NSB_EV_KEY = 4,         /* key: a Unicode character or an NSB_KEY_ code */
	NSB_EV_WHEEL = 5,       /* x, y: the scroll in pixels */
	NSB_EV_LEAVE = 6        /* the pointer left the view */
};
#define NSB_MOD_SHIFT   0x0200u
#define NSB_MOD_CMD     0x0100u
#define NSB_MOD_OPTION  0x0800u
#define NSB_MOD_CONTROL 0x1000u
#define NSB_MOD_BUTTON  0x0080u

/* keys that are not characters (NetSurf's own key codes where it has them, desktop/browser_window.h) */
enum {
	NSB_KEY_LEFT = 28, NSB_KEY_RIGHT = 29, NSB_KEY_UP = 30, NSB_KEY_DOWN = 31,
	NSB_KEY_BACKSPACE = 8, NSB_KEY_TAB = 9, NSB_KEY_RETURN = 13, NSB_KEY_ESCAPE = 27, NSB_KEY_DELETE = 127,
	NSB_KEY_PAGE_UP = 0x1001, NSB_KEY_PAGE_DOWN = 0x1002, NSB_KEY_HOME = 0x1003, NSB_KEY_END = 0x1004
};

struct nsb_event {
	nsb_u32 type;
	nsb_u32 mods;
	nsb_s32 x, y;
	nsb_u32 key;
};

/* commands from the menus and the toolbar */
enum {
	NSB_CMD_NONE = 0,
	NSB_CMD_GO = 1,         /* url: what the owner typed (a web address, or words to search for) */
	NSB_CMD_BACK = 2,
	NSB_CMD_FORWARD = 3,
	NSB_CMD_RELOAD = 4,
	NSB_CMD_STOP = 5,
	NSB_CMD_HOME = 6,
	NSB_CMD_SCROLL = 7,     /* to scroll_x, scroll_y (the Mac's scroll bars) */
	NSB_CMD_COPY = 8,       /* the selection's text into text[] (out) */
	NSB_CMD_SELECT_ALL = 9,
	NSB_CMD_PASTE = 10,     /* url holds the text to type into the focused field */
	NSB_CMD_FIND = 11,      /* url: the text to find; key 1 backwards */
	NSB_CMD_SCALE = 12      /* scroll_x: the new scale in percent */
};

/* the picture's formats */
enum {
	NSB_DEPTH_32 = 32,      /* 0x00RRGGBB, the Mac's 32-bit pixel */
	NSB_DEPTH_1 = 1         /* black and white, dithered (no Colour QuickDraw) */
};

/* state bits out */
#define NSB_ST_BUSY        0x0001u  /* a page is loading */
#define NSB_ST_BACK        0x0002u  /* Back can be chosen */
#define NSB_ST_FORWARD     0x0004u
#define NSB_ST_TITLE       0x0010u  /* title[] changed */
#define NSB_ST_URL         0x0020u  /* url_out[] changed */
#define NSB_ST_STATUS      0x0040u  /* status[] changed */
#define NSB_ST_EXTENT      0x0080u  /* extent_w/extent_h changed: the scroll bars */
#define NSB_ST_SCROLLED    0x0100u  /* the engine moved the view (scroll_x/scroll_y out) */
#define NSB_ST_TEXT        0x0200u  /* text[] holds an answer (COPY) */
#define NSB_ST_SECURE      0x0400u  /* the page came over a verified TLS connection */
#define NSB_ST_INSECURE    0x0800u  /* the page is https but the certificate was not verified */
#define NSB_ST_SELECTION   0x1000u  /* there is a selection: Copy can be chosen */
#define NSB_ST_QUIT        0x8000u  /* the engine has stopped (out of memory, a fault): the program says so */

/* pointer shapes */
enum { NSB_PTR_ARROW = 0, NSB_PTR_HAND = 1, NSB_PTR_IBEAM = 2, NSB_PTR_WAIT = 3, NSB_PTR_CROSS = 4 };

#define NSB_MAX_EVENTS 32

struct nsb_frame {
	/* in: the Mac's view */
	nsb_u32 version;                /* NSB_VERSION */
	nsb_addr pixels;                /* the picture: depth 32 or 1, rowbytes, width x height (view) */
	nsb_u32 rowbytes;
	nsb_s32 width, height;
	nsb_u32 depth;
	nsb_u32 now_ms;                 /* the Mac's clock in milliseconds (wraps) */
	nsb_u32 time_unix;              /* seconds since 1970 (the Mac's clock) */
	nsb_u32 cmd;                    /* NSB_CMD_ */
	nsb_s32 scroll_x, scroll_y;     /* with NSB_CMD_SCROLL */
	nsb_u32 key;                    /* with some commands */
	nsb_u32 nevents;
	struct nsb_event ev[NSB_MAX_EVENTS];
	char url[1024];                 /* with NSB_CMD_GO and NSB_CMD_PASTE */
	nsb_u32 budget_ms;              /* how long a frame may work before it answers (the ARM's 2 s limit, the 68k's menus) */
	nsb_u32 reserved_in[7];

	/* out */
	nsb_u32 state;                  /* NSB_ST_ */
	nsb_s32 dirty_l, dirty_t, dirty_r, dirty_b;   /* the part of the picture that changed (r, b exclusive; l >= r: none) */
	nsb_s32 extent_w, extent_h;     /* the page's size, for the scroll bars */
	nsb_s32 sx, sy;                 /* where the view is on the page */
	nsb_u32 pointer;                /* NSB_PTR_ */
	nsb_u32 progress;               /* percent, while busy */
	nsb_u32 next_ms;                /* call again in this many ms at the latest (0: as soon as there are no events) */
	nsb_u32 mem_used;               /* bytes the engine has from the Mac */
	char title[256];
	char url_out[1024];
	char status[256];
	char text[4096];                /* NSB_ST_TEXT */
	nsb_u32 reserved_out[8];
};

/* asks: the engine's network and clock, served by the Mac (mac/browser/mac/net.c) or by the host test (host/hostmain.c).
   Strings and data go through the SDK's ask box (a68ask.h: path[] and data[]). */
#define NSB_ASK(a, b, c, d) ((nsb_u32)(a) << 24 | (nsb_u32)(b) << 16 | (nsb_u32)(c) << 8 | (nsb_u32)(d))
#define NSB_ASK_RESOLVE  NSB_ASK('N', 'K', 'R', 'S')  /* box.path: a host name -> a token (0: failed at once) */
#define NSB_ASK_RESOLVED NSB_ASK('N', 'K', 'R', 'D')  /* a0: token -> 0 pending, 1 found (box.value: IPv4), else failed */
#define NSB_ASK_OPEN     NSB_ASK('N', 'K', 'O', 'P')  /* a0: IPv4, a1: port -> a connection (0: none free) */
#define NSB_ASK_STATE    NSB_ASK('N', 'K', 'S', 'T')  /* a0: connection -> NSB_NET_ (box.value: bytes waiting) */
#define NSB_ASK_SEND     NSB_ASK('N', 'K', 'S', 'N')  /* a0: connection, a1: length (box.data) -> bytes taken, or NSB_NET_ERR */
#define NSB_ASK_RECV     NSB_ASK('N', 'K', 'R', 'V')  /* a0: connection, a1: most -> bytes into box.data, 0 none yet,
                                                         NSB_NET_EOF, NSB_NET_ERR */
#define NSB_ASK_CLOSE    NSB_ASK('N', 'K', 'C', 'L')  /* a0: connection */
#define NSB_ASK_RANDOM   NSB_ASK('N', 'K', 'R', 'N')  /* -> 32 bits from the Mac's clocks and mouse */
#define NSB_ASK_YIELD    NSB_ASK('N', 'K', 'Y', 'D')  /* nothing: the Mac gets a moment (long work on the ARM) */

enum { NSB_NET_CONNECTING = 0, NSB_NET_OPEN = 1, NSB_NET_CLOSED = 2 };
#define NSB_NET_EOF 0xFFFFFFFEu
#define NSB_NET_ERR 0xFFFFFFFFu

#endif
