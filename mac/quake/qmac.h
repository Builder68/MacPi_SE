/* qmac.h - what Quake's ARM image and its Mac front end share (mac/quake/README.md). GPL-2.0-or-later.
 * Both sides read these structures in Mac RAM: 32-bit fields, big-endian, no padding.
 *
 * Selector 1 (init): a[0] = the Mac address of a struct qinit. Selector 2 (frame): a[0] = a struct qframe.
 * Either may stop to ask the Mac for a file (A68NativeStart/Resume): the code is in resultLo, the arguments in
 * arg[0..2], the path and the data in the mailbox (struct qbox). Both return QR_OK, or QR_ERROR with the reason
 * in qframe.msg / qinit.msg (Quake's Sys_Error), or QR_QUIT. */
#ifndef QMAC_H
#define QMAC_H

#ifdef __aarch64__
typedef unsigned int qu32;      /* a Mac long */
typedef int qs32;
#else
typedef unsigned long qu32;
typedef long qs32;
#endif

#define QMAC_VERSION 2         /* 2: sound (qinit.sound, struct qsound) */
#define QS_INIT  1
#define QS_FRAME 2
#define QR_OK    0
#define QR_ERROR 1
#define QR_QUIT  2

/* the asks; paths are Mac partial paths (":id1:pak0.pak"), from the program's folder */
#define QA_OPEN  0x514F504EUL   /* 'QOPN' a0 = QO_*; path in box.path -> ref, or 0xFFFFFFFF; box.value = length */
#define QA_READ  0x51524420UL   /* 'QRD ' a0 = ref, a1 = position, a2 = bytes (<= QBOX_DATA) -> bytes read into box.data */
#define QA_WRITE 0x51575220UL   /* 'QWR ' a0 = ref, a1 = position, a2 = bytes from box.data -> bytes written */
#define QA_CLOSE 0x51434C53UL   /* 'QCLS' a0 = ref */
#define QA_MKDIR 0x51444952UL   /* 'QDIR' path in box.path */
#define QO_READ   0
#define QO_WRITE  1             /* created if missing, emptied */
#define QO_APPEND 2             /* created if missing */

#define QBOX_DATA (256L * 1024)
struct qbox {
	qu32 value;
	qu32 spare;
	char path[256];
	unsigned char data[QBOX_DATA];
};

struct qinit {
	qu32 version;          /* QMAC_VERSION */
	qu32 box;              /* the mailbox (struct qbox) */
	qu32 mem, memsize;     /* Quake's memory: the picture buffers for QMAX_W x QMAX_H first, then the hunk */
	qu32 sound;            /* a struct qsound, or 0: no sound */
	char args[256];                 /* the command line ("-mem 16" and so on), no program name */
	char msg[256];                  /* why it stopped */
};

#define QK_MOUSE 0x80           /* keys[]: 0x80-0x82 the mouse buttons; else ADB key codes (Inside Macintosh V-191) */
#define QK_QUIT  0xFF            /* the Mac quits: Quake saves config.cfg and the frame answers QR_QUIT */
#define QK_DOWN  0x8000
/* the window can change size at any frame: Quake then draws at the new size (width, height: up to QMAX_W x QMAX_H,
   width a multiple of 8) and the picture is width*scale x height*scale pixels at out */
#define QMAX_W 1280
#define QMAX_H 1024
/* the picture buffers at the front of Quake's memory: picture and depth (3 bytes a pixel), the surface cache */
#define QVID_BYTES ((qu32)QMAX_W * QMAX_H * 6 + 450UL * 1024)
struct qframe {
	qu32 width, height;    /* the picture Quake draws */
	qu32 out, outrow;      /* the window's picture */
	qu32 depth, scale;     /* its depth (8: Quake's own colours, 16 or 32: direct) and 1 or 2 */
	qu32 nkeys;
	unsigned short keys[64];        /* key code | QK_DOWN when pressed */
	qs32 mx, my;                    /* the mouse moved this far since the last frame */
	qu32 flags;            /* out: QF_* */
	unsigned char pal[768];         /* out: Quake's colours (QF_PALETTE) */
	char msg[256];                  /* out: why it stopped */
};
#define QF_PALETTE 1            /* pal changed (an 8-bit window needs a new colour table) */
#define QF_DRAWN   2            /* a new picture is in out */
#define QF_MOUSE   4            /* Quake wants the mouse (playing, not in the menu, the console or a demo) */

/* Sound: Quake mixes into a ring in Mac RAM, ahead of what the Mac has played; the Mac's Sound Manager takes from it
   at interrupt time (between frames: nothing on the Mac runs while the ARM code does) and plays silence where Quake
   has not mixed yet. Frame t (one sample a channel) is at ring + (t mod frames) * chans * bits / 8; 16-bit samples
   are signed and big-endian, 8-bit ones unsigned (0x80 is silence), as the Sound Manager wants them. */
struct qsound {
	qu32 rate;             /* frames a second */
	qu32 bits, chans;      /* 16 and 2, or 8 and 1 */
	qu32 frames;           /* the ring's length in frames, a power of 2 */
	qu32 ring;             /* its Mac address */
	volatile qu32 played;  /* frames the Mac has taken (moved by the Mac only) */
	volatile qu32 mixed;   /* frames Quake has mixed (moved by Quake only); the Mac never takes past it */
	qu32 spare;
};

_Static_assert(sizeof(struct qbox) == 264 + QBOX_DATA, "qbox");
_Static_assert(sizeof(struct qinit) == 20 + 512, "qinit");
_Static_assert(sizeof(struct qsound) == 32, "qsound");
_Static_assert(__builtin_offsetof(struct qframe, mx) == 156 && __builtin_offsetof(struct qframe, pal) == 168
               && sizeof(struct qframe) == 1192, "qframe");
#endif
