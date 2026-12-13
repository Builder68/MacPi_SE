// SPDX-License-Identifier: MPL-2.0
/* mac/installer/installer.c - "Aurora68 Installer": the release's programs, extensions and control panels onto the
 * startup disk, from the Mac itself. MPL-2.0.
 *
 * Backstory. Until release 0.23 the programs came on the Apps disk (Aurora68-Apps.img, the volume "Aurora68" the
 * kernel mounts beside the user's own startup disk) in their folders, with the extensions in a folder "Extensions
 * (to install)" and a Read Me saying where each one goes. On a PC, tools/mac/aurora68-layout.py install did the same
 * to a disk image the Mac was not running from. On 13 December 2026, packaging 0.23, the owner asked for "an installer
 * to move or install to the primary boot system disk": this is it, the Mac-side twin of that script.
 *
 * What it does, from the folder "Aurora68" beside it (on the Apps disk: the volume's top) to the startup disk:
 *   - each folder of programs ticked in the window into the folder "Aurora68" at the top of the startup disk,
 *     the folders inside them too (Aurora68 Play's Music); the user's own files there are left as they are;
 *   - every extension (file types INIT, adev, RDEV, appe, PRER, thng) into the System Folder's Extensions folder and
 *     every control panel (cdev) into Control Panels, wherever it is in the tree: "Extensions (to install)", Lagoon's
 *     Lagoon EtherTalk; on System 6 into the System Folder itself;
 *   - a file that is already there under the same name, and the programs' names before 21 November 2026 (PiDisk,
 *     Sound PiStorm, PiPlay...), are moved aside into the folder "Aurora68 Old Versions" at the top of the disk,
 *     never deleted: an extension that is running keeps running until the restart, and the user throws the folder
 *     away once the new ones work. Two copies of an extension would both start (two sound outputs, two menu clocks).
 * Copy or move: from another disk (the Apps disk, a floppy, a server) the files are copied, with both forks, their
 * Finder information and dates; when the folder "Aurora68" is on the startup disk already (copied there by hand, or
 * unpacked from the release's Mac folder), they are moved, which takes no time and no room. Programs already where
 * they belong are left alone. The Finder's "has been inited" flag is cleared on each new file, so that the Finder
 * reads its icons again.
 *
 * The window, as the Human Interface Guidelines (1992) have it and as the other programs: a movable modal window
 * (dBoxProc with a title would be System 7 only, so a plain document window without a close box) that fits the SE's
 * 512 x 342 screen, a check box per folder, one to move the old names aside, the startup disk's name with the room
 * needed and free, the default button outlined; while it works, a progress bar and the file's name, Command-period
 * stops between files. Apple, File and Edit menus with the standard key equivalents. At the end it says what it did
 * and offers Restart.
 *
 * Built with the C kit in mac/c (mac/c/README.md), 68020 code, System 6.0.8 and 7.x. Tested in the QEMU testbed with
 * System 7.1 (docs/09, "Aurora68 Installer").
 */
#include "toolbox.h"
#include "screens.h"

#define RELEASE "0.23.1"

/* ---- the File Manager (mac/installer/fs.s) ---- */
/* one block big enough for every call's record (CInfoPBRec 108 bytes, HVolumeParam 122), fields by offset (Inside
   Macintosh IV, File Manager) */
typedef union { long align; unsigned char b[128]; } PB;
#define F8(p, o)   (*(unsigned char *)((p)->b + (o)))
#define F16(p, o)  (*(short *)((p)->b + (o)))
#define F32(p, o)  (*(long *)((p)->b + (o)))
#define FPTR(p, o) (*(void **)((p)->b + (o)))
enum {
	O_NAME = 18, O_VREF = 22, O_REFNUM = 24, O_PERM = 27, O_MISC = 28, O_INDEX = 28, O_ATTRIB = 30,
	O_BUFFER = 32, O_REQ = 36, O_ACT = 40, O_POSMODE = 44, O_POSOFF = 46,
	O_FINFO = 32, O_NEWDIR = 36, O_DIRID = 48, O_LGLEN = 54, O_RLGLEN = 64, O_CRDAT = 72, O_MDDAT = 76,
	O_XINFO = 84, O_PARID = 100,
	O_VALBLK = 48, O_VFRBLK = 62, O_VFNDR = 90,          /* HVolumeParam */
	O_FCBVREF = 52, O_FCBPARID = 58                      /* FCBPBRec */
};
short ins_PBClose(PB *), ins_PBRead(PB *), ins_PBWrite(PB *), ins_PBFlushVol(PB *), ins_PBHOpen(PB *),
      ins_PBHGetVInfo(PB *), ins_PBHCreate(PB *), ins_PBHDelete(PB *), ins_PBHOpenRF(PB *), ins_PBHRename(PB *),
      ins_PBCatMove(PB *), ins_PBDirCreate(PB *), ins_PBGetFCBInfo(PB *), ins_PBGetCatInfo(PB *), ins_PBSetCatInfo(PB *);
short ins_FindFolder(short vRefNum, long type, int create, short *vref, long *dirid);
void ins_ShutDwnStart(void);
#define fnfErr     (-43)
#define eofErr     (-39)
#define dskFulErr  (-34)
#define fsRdPerm   1
#define fsRdWrPerm 3
#define ROOT_DIR   2L
#define ATTR_DIR   0x10
#define FL_INITED  0x0100

/* ---- low memory and small helpers ---- */
#define LM_CURAPREFNUM (*(volatile short *)0x900)
#define LM_BOOTDRIVE   (*(volatile short *)0x210)
static unsigned char pbuf[256];
static int use_wne, fg = 1;
static short gestalt(long sel, long *resp)
{
	register long d0 __asm__("d0") = sel;
	register long a0 __asm__("a0");
	__asm__ volatile(".short 0xA1AD" : "+d"(d0), "=a"(a0) : : "d1", "d2", "a1", "memory", "cc");
	*resp = a0;
	return (short)d0;
}
static void *tool_trap(short t)
{
	register long d0 __asm__("d0") = t;
	register void *a0 __asm__("a0");
	__asm__ volatile(".short 0xA746" : "+d"(d0), "=a"(a0) : : "d1", "d2", "a1", "memory", "cc");
	return a0;
}
static int next_event(EventRecord *ev, long sleep)
{
	if (use_wne) return WaitNextEvent(everyEvent, ev, sleep, 0);
	SystemTask();
	return GetNextEvent(everyEvent, ev);
}
/* Pascal strings */
static void pcpy(unsigned char *d, const unsigned char *s) { memcpy(d, s, (unsigned long)s[0] + 1); }
static void pcat(unsigned char *d, const char *s)
{
	while (*s && d[0] < 255) d[++d[0]] = (unsigned char)*s++;
}
static void pcatp(unsigned char *d, const unsigned char *s)
{
	for (int i = 1; i <= s[0] && d[0] < 255; i++) d[++d[0]] = s[i];
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int peq(const unsigned char *a, const char *b)
{
	unsigned long n = strlen(b);
	if (a[0] != n) return 0;
	for (unsigned long i = 0; i < n; i++) if (lower(a[i + 1]) != lower((unsigned char)b[i])) return 0;
	return 1;
}
/* C text */
static void cat(char *d, const char *s) { d += strlen(d); while ((*d++ = *s++)) { } }
static void catp(char *d, const unsigned char *s) { d += strlen(d); memcpy(d, s + 1, s[0]); d[s[0]] = 0; }
static void fmt_num(char *b, unsigned long v)
{
	char t[12]; int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *b++ = t[--n];
	*b = 0;
}
static void fmt_size(char *b, unsigned long bytes)
{
	if (bytes < 1048576UL) { fmt_num(b, (bytes + 1023) / 1024); cat(b, " K"); return; }
	unsigned long tenths = (bytes * 10 + 524288UL) / 1048576UL;
	fmt_num(b, tenths / 10);
	char d[3] = { '.', (char)('0' + tenths % 10), 0 };
	cat(b, d); cat(b, " MB");
}

/* ---- the File Manager, by name in a folder ---- */
static void pb_clear(PB *p) { memset(p, 0, sizeof *p); }
/* the catalog information of NAME in DIR (dir ID at 48 becomes the item's own number) */
static short cat_info(short vref, long dir, const unsigned char *name, PB *p)
{
	pb_clear(p);
	FPTR(p, O_NAME) = (void *)name;
	F16(p, O_VREF) = vref;
	F32(p, O_DIRID) = dir;
	return ins_PBGetCatInfo(p);
}
static int exists(short vref, long dir, const unsigned char *name, int *is_dir, long *id)
{
	PB p;
	if (cat_info(vref, dir, name, &p)) return 0;
	if (is_dir) *is_dir = (F8(&p, O_ATTRIB) & ATTR_DIR) != 0;
	if (id) *id = F32(&p, O_DIRID);
	return 1;
}
static short cat_move(short vref, long from, const unsigned char *name, long to)
{
	PB p;
	pb_clear(&p);
	FPTR(&p, O_NAME) = (void *)name;
	F16(&p, O_VREF) = vref;
	F32(&p, O_DIRID) = from;
	F32(&p, O_NEWDIR) = to;
	return ins_PBCatMove(&p);
}
static short h_delete(short vref, long dir, const unsigned char *name)
{
	PB p;
	pb_clear(&p);
	FPTR(&p, O_NAME) = (void *)name;
	F16(&p, O_VREF) = vref;
	F32(&p, O_DIRID) = dir;
	return ins_PBHDelete(&p);
}
static short h_rename(short vref, long dir, const unsigned char *name, const unsigned char *to)
{
	PB p;
	pb_clear(&p);
	FPTR(&p, O_NAME) = (void *)name;
	F16(&p, O_VREF) = vref;
	F32(&p, O_DIRID) = dir;
	FPTR(&p, O_MISC) = (void *)to;
	return ins_PBHRename(&p);
}
/* a folder NAME in DIR, made when it is not there (its Finder information from SRC when given); its ID, or 0 */
static long make_dir(short vref, long dir, const unsigned char *name, const PB *src, short *err)
{
	int isdir = 0; long id = 0;
	*err = 0;
	if (exists(vref, dir, name, &isdir, &id)) return isdir ? id : 0;
	PB p;
	pb_clear(&p);
	FPTR(&p, O_NAME) = (void *)name;
	F16(&p, O_VREF) = vref;
	F32(&p, O_DIRID) = dir;
	if ((*err = ins_PBDirCreate(&p)) != 0) return 0;
	id = F32(&p, O_DIRID);
	if (src) {                                   /* its window's place and view, the Finder to place its icon */
		PB q;
		if (!cat_info(vref, dir, name, &q)) {
			memcpy(q.b + O_FINFO, src->b + O_FINFO, 16);
			memcpy(q.b + O_XINFO, src->b + O_XINFO, 16);
			F16(&q, O_FINFO + 8) &= (short)~FL_INITED;
			F32(&q, O_DIRID) = dir;
			ins_PBSetCatInfo(&q);
		}
	}
	return id;
}

/* ---- where things are ---- */
static short src_vref, dst_vref;
static long src_root, src_parent;                /* the folder "Aurora68" beside the installer (0 when missing), its parent */
static long sys_dir, ext_dir, cp_dir, start_dir; /* the startup disk's System Folder and its folders */
static unsigned char dst_name[32];
static unsigned long dst_block = 512, dst_free;
static int have_folders;                         /* the Folder Manager (System 7) */

static void find_places(void)
{
	PB p;
	/* the installer's own volume and folder: its resource file's control block */
	pb_clear(&p);
	F16(&p, O_REFNUM) = LM_CURAPREFNUM;
	if (!ins_PBGetFCBInfo(&p)) {
		src_vref = F16(&p, O_FCBVREF);
		src_parent = F32(&p, O_FCBPARID);
		int isdir = 0; long id = 0;
		if (exists(src_vref, src_parent, pstr(pbuf, "Aurora68"), &isdir, &id) && isdir) src_root = id;
	}
	/* the startup disk: the volume of the System Folder (BootDrive, a working directory on System 6), its blessed
	   folder in the volume's Finder information */
	long r = 0;
	short v; long d;
	have_folders = !gestalt(TYPE('f', 'o', 'l', 'd'), &r) && (r & 1);
	short boot = LM_BOOTDRIVE;
	if (have_folders && !ins_FindFolder((short)-32768 /* kOnSystemDisk */, TYPE('m', 'a', 'c', 's'), 0, &v, &d)) {
		boot = v; sys_dir = d;
	}
	static unsigned char vname[32];
	pb_clear(&p);
	FPTR(&p, O_NAME) = vname;
	F16(&p, O_VREF) = boot;
	if (!ins_PBHGetVInfo(&p)) {
		dst_vref = F16(&p, O_VREF);
		if (!sys_dir) sys_dir = F32(&p, O_VFNDR);
		pcpy(dst_name, vname);
		dst_block = (unsigned long)F32(&p, O_VALBLK);
		dst_free = (unsigned long)(unsigned short)F16(&p, O_VFRBLK) * dst_block;
	}
	ext_dir = cp_dir = start_dir = sys_dir;
	if (have_folders) {
		if (!ins_FindFolder(dst_vref, TYPE('e', 'x', 't', 'n'), 1, &v, &d)) ext_dir = d;
		if (!ins_FindFolder(dst_vref, TYPE('c', 't', 'r', 'l'), 1, &v, &d)) cp_dir = d;
		if (!ins_FindFolder(dst_vref, TYPE('s', 't', 'r', 't'), 0, &v, &d)) start_dir = d;
	}
	if (!dst_block) dst_block = 512;
}

/* ---- the folders offered ---- */
#define MAX_GROUPS 14
#define EXT_FOLDER "Extensions (to install)"
static struct group { unsigned char name[32]; long id; int ext; void *ctl; } groups[MAX_GROUPS];
static int ngroups;
static void *ctl_old, *btn_install, *btn_quit;

static int is_system_type(long t)
{
	return t == TYPE('I', 'N', 'I', 'T') || t == TYPE('c', 'd', 'e', 'v') || t == TYPE('a', 'd', 'e', 'v') ||
	       t == TYPE('R', 'D', 'E', 'V') || t == TYPE('a', 'p', 'p', 'e') || t == TYPE('P', 'R', 'E', 'R') ||
	       t == TYPE('t', 'h', 'n', 'g');
}

static void list_groups(void)
{
	ngroups = 0;
	if (!src_root) return;
	PB p;
	static unsigned char nm[32];
	for (short i = 1; ngroups < MAX_GROUPS; i++) {
		pb_clear(&p);
		nm[0] = 0;
		FPTR(&p, O_NAME) = nm;
		F16(&p, O_VREF) = src_vref;
		F16(&p, O_INDEX) = i;
		F32(&p, O_DIRID) = src_root;
		if (ins_PBGetCatInfo(&p)) break;
		if (!(F8(&p, O_ATTRIB) & ATTR_DIR)) continue;
		struct group *g = &groups[ngroups++];
		pcpy(g->name, nm);
		g->id = F32(&p, O_DIRID);
		g->ext = peq(nm, EXT_FOLDER);
	}
	/* the extensions first */
	for (int i = 1; i < ngroups; i++)
		if (groups[i].ext) { struct group t = groups[i]; memmove(&groups[1], &groups[0], sizeof groups[0] * (unsigned long)i); groups[0] = t; }
}

/* ---- the work: one walk to count, the same walk to do ---- */
static int doing;                                /* 0 counting, 1 installing */
static unsigned long need_bytes, done_bytes, total_bytes, n_files, n_done, n_moved_aside, n_errors;
static int stopped;
static char errors[600];
static char *copybuf;
#define COPYBUF 32768L

static void progress(const unsigned char *name);
static int check_stop(void);

static void error(const char *what, const unsigned char *name, short err)
{
	n_errors++;
	if (strlen(errors) > sizeof errors - 80) return;
	char b[12];
	cat(errors, what); cat(errors, " \xD2"); catp(errors, name); cat(errors, "\xD3 (error ");
	if (err < 0) { cat(errors, "-"); fmt_num(b, (unsigned long)-err); } else fmt_num(b, (unsigned long)err);
	cat(errors, b); cat(errors, ").\r");
}

/* NAME in DIR into "Aurora68 Old Versions" at the top of the startup disk; a copy of the same name there goes first */
static long old_dir;
static short move_aside(long dir, const unsigned char *name)
{
	short err = 0;
	if (!old_dir) old_dir = make_dir(dst_vref, ROOT_DIR, pstr(pbuf, "Aurora68 Old Versions"), 0, &err);
	if (!old_dir) return err ? err : -1;
	if (dir == old_dir) return 0;
	if (exists(dst_vref, old_dir, name, 0, 0) && h_delete(dst_vref, old_dir, name)) {
		/* still open (an extension that is running) or a folder with files: renamed "NAME 2" ... */
		unsigned char nn[32];
		for (int k = 2; k < 100; k++) {
			char suf[5] = { ' ', 0 };
			fmt_num(suf + 1, (unsigned long)k);
			pcpy(nn, name);
			if (nn[0] > 31 - strlen(suf)) nn[0] = (unsigned char)(31 - strlen(suf));
			pcat(nn, suf);
			if (!exists(dst_vref, old_dir, nn, 0, 0)) { h_rename(dst_vref, old_dir, name, nn); break; }
		}
	}
	err = cat_move(dst_vref, dir, name, old_dir);
	if (!err) n_moved_aside++;
	return err;
}

static unsigned long rounded(long len) { return ((unsigned long)len + dst_block - 1) / dst_block * dst_block; }

/* one fork, open in both, copied in pieces */
static short copy_fork(PB *in, PB *out, const unsigned char *name)
{
	for (;;) {
		F32(in, O_BUFFER) = (long)copybuf; F32(in, O_REQ) = COPYBUF; F16(in, O_POSMODE) = 0; F32(in, O_POSOFF) = 0;
		short e = ins_PBRead(in);
		long got = F32(in, O_ACT);
		if (got > 0) {
			F32(out, O_BUFFER) = (long)copybuf; F32(out, O_REQ) = got; F16(out, O_POSMODE) = 0; F32(out, O_POSOFF) = 0;
			short w = ins_PBWrite(out);
			if (w) return w;
			done_bytes += (unsigned long)got;
			progress(name);
		}
		if (e == eofErr) return 0;
		if (e) return e;
	}
}
static short open_fork(PB *p, short vref, long dir, const unsigned char *name, int rsrc, int perm)
{
	pb_clear(p);
	FPTR(p, O_NAME) = (void *)name;
	F16(p, O_VREF) = vref;
	F32(p, O_DIRID) = dir;
	F8(p, O_PERM) = (unsigned char)perm;
	return rsrc ? ins_PBHOpenRF(p) : ins_PBHOpen(p);
}
static short copy_file(long sdir, const unsigned char *name, long ddir, const PB *info)
{
	PB p;
	pb_clear(&p);
	FPTR(&p, O_NAME) = (void *)name;
	F16(&p, O_VREF) = dst_vref;
	F32(&p, O_DIRID) = ddir;
	short e = ins_PBHCreate(&p);
	if (e) return e;
	for (int rsrc = 0; rsrc < 2 && !e; rsrc++) {
		if (!F32(info, rsrc ? O_RLGLEN : O_LGLEN)) continue;
		PB in, out;
		if ((e = open_fork(&in, src_vref, sdir, name, rsrc, fsRdPerm)) != 0) break;
		if ((e = open_fork(&out, dst_vref, ddir, name, rsrc, fsRdWrPerm)) != 0) { ins_PBClose(&in); break; }
		e = copy_fork(&in, &out, name);
		ins_PBClose(&in);
		short c = ins_PBClose(&out);
		if (!e) e = c;
	}
	if (e) { h_delete(dst_vref, ddir, name); return e; }
	/* the Finder's information and the dates, as the original's; "inited" cleared so the Finder reads the icons */
	PB q;
	if (!cat_info(dst_vref, ddir, name, &q)) {
		memcpy(q.b + O_FINFO, info->b + O_FINFO, 16);
		memcpy(q.b + O_XINFO, info->b + O_XINFO, 16);
		F16(&q, O_FINFO + 8) &= (short)~FL_INITED;
		F32(&q, O_CRDAT) = F32(info, O_CRDAT);
		F32(&q, O_MDDAT) = F32(info, O_MDDAT);
		F32(&q, O_DIRID) = ddir;
		ins_PBSetCatInfo(&q);
	}
	return 0;
}

/* one file of the tree into DDIR: what is there under its name moved aside first; copied from another disk, moved on
   the same one */
static void put_file(long sdir, const unsigned char *name, long ddir, const PB *info)
{
	int same = src_vref == dst_vref;
	if (same && sdir == ddir) return;            /* already in its place */
	unsigned long size = rounded(F32(info, O_LGLEN)) + rounded(F32(info, O_RLGLEN));
	if (!doing) { if (!same) need_bytes += size; total_bytes += size; n_files++; return; }
	if (stopped || check_stop()) return;
	progress(name);
	short e;
	if (exists(dst_vref, ddir, name, 0, 0) && (e = move_aside(ddir, name)) != 0) { error("Could not move aside", name, e); return; }
	if (same) {
		e = cat_move(dst_vref, sdir, name, ddir);
		done_bytes += size;
	} else {
		unsigned long before = done_bytes;
		e = copy_file(sdir, name, ddir, info);
		done_bytes = before + size;
		if (e == dskFulErr) stopped = 1;
	}
	if (e) error(same ? "Could not move" : "Could not copy", name, e);
	else n_done++;
	progress(name);
}

/* every item of folder SDIR into DDIR (0: only extensions and control panels, from "Extensions (to install)") */
static void walk(long sdir, long ddir, int depth)
{
	/* the names first, then the work: a move takes items out of the folder being listed */
	static struct ent { unsigned char name[32]; } ents[4][64];
	if (depth >= 4) return;
	int n = 0;
	PB p;
	for (short i = 1; n < 64; i++) {
		pb_clear(&p);
		FPTR(&p, O_NAME) = ents[depth][n].name;
		ents[depth][n].name[0] = 0;
		F16(&p, O_VREF) = src_vref;
		F16(&p, O_INDEX) = i;
		F32(&p, O_DIRID) = sdir;
		if (ins_PBGetCatInfo(&p)) break;
		n++;
	}
	for (int i = 0; i < n && !stopped; i++) {
		const unsigned char *name = ents[depth][i].name;
		if (cat_info(src_vref, sdir, name, &p)) continue;
		if (F8(&p, O_ATTRIB) & ATTR_DIR) {
			long sub = F32(&p, O_DIRID);
			long dsub = 0;
			if (ddir && doing) {
				int isdir = 0;
				if (exists(dst_vref, ddir, name, &isdir, 0) && !isdir) {
					short e = move_aside(ddir, name);
					if (e) { error("Could not move aside", name, e); continue; }
				}
				short e;
				if (!(dsub = make_dir(dst_vref, ddir, name, &p, &e))) { error("Could not make the folder", name, e); continue; }
			}
			walk(sub, ddir ? (doing ? dsub : 1) : 0, depth + 1);
			continue;
		}
		long t = F32(&p, O_FINFO);
		if (is_system_type(t)) {
			put_file(sdir, name, t == TYPE('c', 'd', 'e', 'v') ? cp_dir : ext_dir, &p);
		} else if (ddir) {
			put_file(sdir, name, ddir, &p);
		}                                            /* the extensions' Read Me stays on the Apps disk */
	}
}

/* the programs' names before 21 November 2026 and the extensions they replace (tools/mac/aurora68-layout.py's lists) */
static const char *const old_ext[] = { "PiDisk", "PiMach", "PiScrn", "Sound PiStorm", "Wi-Fi & Bluetooth",
                                       "Aurora68 Wi-Fi & Bluetooth", 0 };
static const char *const old_apps[] = { "PiPlay", "PiDisplay", "PiSlots", "PiLog", "PiStatus", "PiNet", "PiWiFi",
                                        "PiBlue", "PiPing", "PiColor", "PiScreens", "PiDepth", "PiDepth 8", 0 };
static void old_names(int apps)
{
	long places[8]; int np = 0;
	places[np++] = sys_dir; places[np++] = ext_dir;
	if (cp_dir != ext_dir) places[np++] = cp_dir;
	if (start_dir != sys_dir) places[np++] = start_dir;
	places[np++] = ROOT_DIR;
	int isdir; long id;
	if (exists(dst_vref, ROOT_DIR, pstr(pbuf, "Utilities"), &isdir, &id) && isdir) places[np++] = id;
	if (exists(dst_vref, ROOT_DIR, pstr(pbuf, "Apps"), &isdir, &id) && isdir) places[np++] = id;
	for (int pass = 0; pass < (apps ? 2 : 1); pass++) {
		const char *const *names = pass ? old_apps : old_ext;
		for (int k = 0; names[k]; k++) {
			unsigned char nm[32];
			pstr(nm, names[k]);
			for (int i = 0; i < np; i++) {
				long dir = places[i];
				if (!exists(dst_vref, dir, nm, &isdir, &id)) continue;
				if (isdir) {                     /* a folder named after the program (Apps:PiPlay) holds it */
					dir = id;
					if (!exists(dst_vref, dir, nm, &isdir, 0) || isdir) continue;
				}
				progress(nm);
				short e = move_aside(dir, nm);
				if (e) error("Could not move aside", nm, e);
			}
		}
	}
}

static void count(void)
{
	doing = 0; need_bytes = total_bytes = n_files = 0;
	for (int i = 0; i < ngroups; i++)
		if (groups[i].ctl && GetCtlValue(groups[i].ctl)) walk(groups[i].id, groups[i].ext ? 0 : 1, 0);
}

/* ---- the window ---- */
#define WIN_W 470
#define WIN_H 292
#define ROW0  84
#define ROWH  17
static void *win;
static int installing, done_install;
static Rect r_quit = { WIN_H - 32, WIN_W - 188, WIN_H - 12, WIN_W - 106 };
static Rect r_install = { WIN_H - 32, WIN_W - 90, WIN_H - 12, WIN_W - 16 };
static Rect r_info = { WIN_H - 66, 16, WIN_H - 38, WIN_W - 16 };
static Rect r_bar = { WIN_H - 64, 16, WIN_H - 52, WIN_W - 16 };
static const unsigned char gray_pat[8] = { 0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22 };
static unsigned long last_draw;

static void outline_default(void)
{
	Rect o = r_install;
	InsetRect(&o, -4, -4);
	PenSize(3, 3);
	if (installing || !src_root) PenPat(gray_pat);
	FrameRoundRect(&o, 16, 16);
	PenNormal();
}
static void draw_text(const char *t, short top, short height)
{
	Rect r = { top, 16, (short)(top + height), WIN_W - 16 };
	TETextBox(t, (long)strlen(t), &r, 0);
}
static char line[300];
static void info_line(void)
{
	char b[16];
	line[0] = 0;
	cat(line, "On the startup disk \xD2"); catp(line, dst_name); cat(line, "\xD3: ");
	if (src_vref == dst_vref) { cat(line, "the files are moved, no room needed. "); }
	else { fmt_size(b, need_bytes); cat(line, b); cat(line, " needed, "); fmt_size(b, dst_free); cat(line, b); cat(line, " free."); }
}
static void draw_info(void)
{
	SetPort(win);
	EraseRect(&r_info);
	if (installing) return;
	info_line();
	Rect r = r_info;
	TETextBox(line, (long)strlen(line), &r, 0);
}
static void draw_progress(const unsigned char *name)
{
	SetPort(win);
	Rect b = r_bar;
	FrameRect(&b);
	InsetRect(&b, 1, 1);
	unsigned long tot = total_bytes ? total_bytes : 1;
	unsigned long w = (unsigned long)(b.right - b.left);
	unsigned long d = done_bytes > tot ? tot : done_bytes;
	Rect f = b;
	f.right = (short)(b.left + (short)((unsigned long long)d * w / tot));
	if (f.right > b.right) f.right = b.right;
	FillRect(&f, gray_pat);
	Rect e = b; e.left = f.right; EraseRect(&e);
	Rect t = { (short)(r_bar.bottom + 2), 16, (short)(r_bar.bottom + 18), WIN_W - 16 };
	EraseRect(&t);
	if (name) {
		pstr(pbuf, src_vref == dst_vref ? "Moving " : "Copying ");
		pcat(pbuf, "\xD2"); pcatp(pbuf, name); pcat(pbuf, "\xD3\xC9");
		MoveTo(16, (short)(r_bar.bottom + 14));
		DrawString(pbuf);
	}
}
static void progress(const unsigned char *name)
{
	if (!doing) return;
	if (LM_TICKS - last_draw < 10 && done_bytes < total_bytes) return;
	last_draw = LM_TICKS;
	draw_progress(name);
}
static int check_stop(void)
{
	EventRecord ev;
	SystemTask();
	if (EventAvail(8 /* keyDownMask */, &ev) && GetNextEvent(8, &ev)) {
		int c = (int)(ev.message & charCodeMask);
		if ((ev.modifiers & cmdKey) && c == '.') stopped = 1;
	}
	return stopped;
}

static void draw_all(void)
{
	SetPort(win);
	TextFont(0); TextSize(12);
	TextFace(1);
	pstr(pbuf, "Aurora68 " RELEASE);
	MoveTo(16, 22); DrawString(pbuf);
	TextFace(0);
	if (!src_root) {
		draw_text("The folder \xD2" "Aurora68\xD3 is not beside Aurora68 Installer. Open the installer on the Aurora68 "
		          "disk (the release's Aurora68-Apps.img), or keep it beside its folder Aurora68.", 32, 80);
	} else {
		draw_text("Puts the programs in a folder \xD2" "Aurora68\xD3 at the top of the startup disk, the extensions "
		          "in its System Folder.", 30, 34);
		MoveTo(16, ROW0 - 6); DrawString(pstr(pbuf, "Install:"));
	}
	DrawControls(win);
	outline_default();
	if (installing) draw_progress(0);
	else draw_info();
}

static void make_controls(void)
{
	btn_quit = NewControl(win, &r_quit, pstr(pbuf, "Quit"), 1, 0, 0, 1, pushButProc, 0);
	btn_install = NewControl(win, &r_install, pstr(pbuf, "Install"), 1, 0, 0, 1, pushButProc, 0);
	if (!src_root) { HiliteControl(btn_install, 255); return; }
	int rows = (ngroups + 1) / 2;
	if (rows < 4) rows = 4;
	for (int i = 0; i < ngroups; i++) {
		int col = i / rows, row = i % rows;
		Rect r = { (short)(ROW0 + row * ROWH), (short)(24 + col * 236), (short)(ROW0 + row * ROWH + 16), (short)(24 + col * 236 + (col ? 196 : 230)) };
		unsigned char t[64];
		if (groups[i].ext) pstr(t, "Extensions and control panels");
		else pcpy(t, groups[i].name);
		groups[i].ctl = NewControl(win, &r, t, 1, 1, 0, 1, checkBoxProc, 0);
	}
	Rect r = { (short)(ROW0 + rows * ROWH + 6), 24, (short)(ROW0 + rows * ROWH + 22), WIN_W - 16 };
	ctl_old = NewControl(win, &r, pstr(pbuf, "Move the old versions aside (PiPlay, PiDisk and the others)"), 1, 1, 0, 1, checkBoxProc, 0);
}

static void set_enabled(int on)
{
	for (int i = 0; i < ngroups; i++) if (groups[i].ctl) HiliteControl(groups[i].ctl, on ? 0 : 255);
	if (ctl_old) HiliteControl(ctl_old, on ? 0 : 255);
	HiliteControl(btn_quit, on ? 0 : 255);
	HiliteControl(btn_install, on && src_root ? 0 : 255);
	SetPort(win);
	outline_default();
}

/* a modal box centred on the main screen: HEAD in bold, BODY, one or two buttons (the last one the default);
   returns the button chosen, 1 or 2 */
static void update(void *w);
static int modal(const char *head, const char *body, const char *b1, const char *b2)
{
	Rect s[SCR_MAX];
	scr_list(s);
	int w = 380, h = 112;
	unsigned long len = strlen(body);
	h += (int)(len / 56) * 12;
	for (unsigned long i = 0; i < len; i++) if (body[i] == '\r') h += 12;
	if (h > 300) h = 300;
	int sw = s[0].right - s[0].left, sh = s[0].bottom - s[0].top - scr_mbar();
	Rect r;
	r.left = (short)(s[0].left + (sw - w) / 2); r.right = (short)(r.left + w);
	r.top = (short)(s[0].top + scr_mbar() + (sh - h) / 3); r.bottom = (short)(r.top + h);
	void *box = NewWindow(0, &r, pstr(pbuf, ""), 1, 1 /* dBoxProc */, (void *)-1, 0, 0);
	SetPort(box);
	Rect rb2 = { (short)(h - 32), (short)(w - 90), (short)(h - 12), (short)(w - 16) };
	Rect rb1 = { (short)(h - 32), (short)(w - 188), (short)(h - 12), (short)(w - 106) };
	Rect text = { 34, 16, (short)(h - 40), (short)(w - 16) };
	void *c2 = NewControl(box, &rb2, pstr(pbuf, b2 ? b2 : b1), 1, 0, 0, 1, pushButProc, 0);
	void *c1 = b2 ? NewControl(box, &rb1, pstr(pbuf, b1), 1, 0, 0, 1, pushButProc, 0) : 0;
	EventRecord ev;
	int done = 0;
	while (!done) {
		if (!next_event(&ev, 10)) continue;
		if (ev.what == updateEvt && (void *)ev.message != box) { update((void *)ev.message); SetPort(box); continue; }
		switch (ev.what) {
		case diskEvt: disk_event(&ev); break;
		case updateEvt:
			BeginUpdate(box);
			TextFont(0); TextSize(12); TextFace(1); MoveTo(16, 24); DrawString(pstr(pbuf, head)); TextFace(0);
			TextFont(3); TextSize(10);
			TETextBox(body, (long)len, &text, 0);
			TextFont(0); TextSize(12);
			DrawControls(box);
			{ Rect o = rb2; InsetRect(&o, -4, -4); PenSize(3, 3); FrameRoundRect(&o, 16, 16); PenNormal(); }
			EndUpdate(box);
			break;
		case mouseDown: {
			Point p = ev.where;
			void *w2 = 0, *ctl = 0;
			if (FindWindow(pt_long(p), &w2) != inContent || w2 != box) { SysBeep(1); break; }
			GlobalToLocal(&p);
			if (FindControl(pt_long(p), box, &ctl) && TrackControl(ctl, pt_long(p), 0)) {
				if (ctl == c2) done = b2 ? 2 : 1;
				else if (ctl == c1) done = 1;
			}
			break;
		}
		case keyDown: case autoKey: {
			int c = (int)(ev.message & charCodeMask);
			void *hit = 0;
			if (c == 0x0D || c == 0x03) { hit = c2; done = b2 ? 2 : 1; }
			else if (c == 0x1B || ((ev.modifiers & cmdKey) && c == '.')) { hit = c1 ? c1 : c2; done = 1; }
			if (hit) { HiliteControl(hit, 1); unsigned long t = LM_TICKS + 8; while (LM_TICKS < t) { } }
			break;
		}
		case osEvt:
			if (((unsigned long)ev.message >> 24) == suspendResumeMessage) fg = ev.message & resumeFlag;
			break;
		}
	}
	DisposeWindow(box);
	SetPort(win);
	return done;
}

static char report[900];
static void install(void)
{
	count();
	if (!n_files && !(ctl_old && GetCtlValue(ctl_old))) {
		modal("Nothing to install", "Tick the folders to install, or the programs are already in their places on this disk.", "OK", 0);
		return;
	}
	if (src_vref != dst_vref && need_bytes + 65536UL > dst_free) {
		char b[16];
		report[0] = 0;
		cat(report, "The programs ticked need "); fmt_size(b, need_bytes); cat(report, b);
		cat(report, ", and the startup disk \xD2"); catp(report, dst_name); cat(report, "\xD3 has ");
		fmt_size(b, dst_free); cat(report, b); cat(report, " free. Untick some of them (Aurora68 Browser is the largest), "
		       "or make room on the disk.");
		modal("Not enough room", report, "OK", 0);
		return;
	}
	if (!copybuf && !(copybuf = mac_newptr(COPYBUF))) {
		modal("Not enough memory", "Aurora68 Installer needs 32 K more memory. Give it more in the Finder's Get Info window.", "OK", 0);
		return;
	}
	installing = 1; stopped = 0; n_errors = 0; n_done = 0; n_moved_aside = 0; errors[0] = 0; old_dir = 0;
	set_enabled(0);
	draw_info();
	done_bytes = 0; last_draw = 0;
	draw_progress(0);
	doing = 1;
	old_names(ctl_old && GetCtlValue(ctl_old));
	long top = 0;
	short e = 0;
	int any_apps = 0;
	for (int i = 0; i < ngroups; i++) if (!groups[i].ext && GetCtlValue(groups[i].ctl)) any_apps = 1;
	if (any_apps) {
		int isdir = 0;
		pstr(pbuf, "Aurora68");
		if (exists(dst_vref, ROOT_DIR, pbuf, &isdir, 0) && !isdir) {
			e = move_aside(ROOT_DIR, pbuf);
			if (e) error("Could not move aside", pbuf, e);
		}
		PB info;
		int have = !cat_info(src_vref, src_parent, pbuf, &info) && src_root;
		top = make_dir(dst_vref, ROOT_DIR, pstr(pbuf, "Aurora68"), have ? &info : 0, &e);
		if (!top) error("Could not make the folder", pstr(pbuf, "Aurora68"), e);
	}
	for (int i = 0; i < ngroups && !stopped; i++) {
		struct group *g = &groups[i];
		if (!GetCtlValue(g->ctl)) continue;
		if (g->ext) { walk(g->id, 0, 0); continue; }
		if (!top) continue;
		short err;
		PB info;
		cat_info(src_vref, src_root, g->name, &info);
		long d = make_dir(dst_vref, top, g->name, &info, &err);
		if (!d) { error("Could not make the folder", g->name, err); continue; }
		walk(g->id, d, 1);
	}
	doing = 0;
	{ PB p; pb_clear(&p); F16(&p, O_VREF) = dst_vref; ins_PBFlushVol(&p); }
	done_bytes = total_bytes;
	draw_progress(0);
	installing = 0;
	done_install = 1;

	char b[16];
	report[0] = 0;
	if (stopped) cat(report, "Stopped before the end: the files before it are in place. ");
	fmt_num(b, n_done); cat(report, b);
	cat(report, n_done == 1 ? " file " : " files ");
	cat(report, src_vref == dst_vref ? "moved" : "copied");
	cat(report, " to \xD2"); catp(report, dst_name); cat(report, "\xD3: the programs in the folder Aurora68 at its top, the "
	    "extensions and control panels in the System Folder.");
	if (n_moved_aside) {
		cat(report, " ");
		fmt_num(b, n_moved_aside); cat(report, b);
		cat(report, n_moved_aside == 1 ? " older file is" : " older files are");
		cat(report, " in the folder \xD2" "Aurora68 Old Versions\xD3 at the top of the disk: throw it away once the new ones work.");
	}
	if (n_errors) { cat(report, "\r\r"); cat(report, errors); }
	cat(report, "\rThe new extensions start when the Macintosh restarts.");
	int r = modal(n_errors ? "Aurora68 is installed, with problems" : stopped ? "Installation stopped" : "Aurora68 is installed",
	              report, "Quit", "Restart");
	set_enabled(1);
	SetPort(win);
	InvalRect(PORT_RECT(win));
	if (r == 2) ins_ShutDwnStart();
	else ExitToShell();
}

/* ---- menus and events ---- */
enum { M_APPLE = 128, M_FILE, M_EDIT };
static void *m_apple, *m_file, *m_edit;
static int quit;
static void about(void)
{
	modal("Aurora68 Installer " RELEASE,
	      "Puts the Aurora68 programs, extensions and control panels on the startup disk: copied from the Aurora68 disk, "
	      "or moved when they are on the startup disk already. Older versions are moved aside, never deleted.\r\r"
	      "Part of Aurora68. Free software under the Mozilla Public License 2.0.", "OK", 0);
}
static void setup_menus(void)
{
	unsigned char t[2] = { 1, 0x14 };
	m_apple = NewMenu(M_APPLE, t);
	AppendMenu(m_apple, pstr(pbuf, "About Aurora68 Installer\xC9;(-"));
	AddResMenu(m_apple, TYPE('D', 'R', 'V', 'R'));
	InsertMenu(m_apple, 0);
	m_file = NewMenu(M_FILE, pstr(pbuf, "File"));
	AppendMenu(m_file, pstr(pbuf, "Quit/Q"));
	InsertMenu(m_file, 0);
	m_edit = NewMenu(M_EDIT, pstr(pbuf, "Edit"));
	AppendMenu(m_edit, pstr(pbuf, "Undo/Z;(-;Cut/X;Copy/C;Paste/V;Clear"));
	InsertMenu(m_edit, 0);
	DrawMenuBar();
}
static void fix_menus(void)
{
	int da = FrontWindow() != win;
	for (int i = 1; i <= 6; i++) { if (da && i != 2) EnableItem(m_edit, i); else DisableItem(m_edit, i); }
}
static void do_menu(long mr)
{
	int id = (int)(mr >> 16), item = (int)(mr & 0xFFFF);
	SetPort(win);
	if (id == M_APPLE) {
		if (item == 1) about();
		else { GetItem(m_apple, item, pbuf); OpenDeskAcc(pbuf); SetPort(win); }
	} else if (id == M_FILE) {
		quit = 1;
	} else if (id == M_EDIT) {
		SystemEdit(item - 1);
	}
	HiliteMenu(0);
}
static void click(Point p)
{
	void *ctl = 0;
	SetPort(win);
	GlobalToLocal(&p);
	if (!FindControl(pt_long(p), win, &ctl) || !TrackControl(ctl, pt_long(p), 0)) return;
	if (ctl == btn_quit) { quit = 1; return; }
	if (ctl == btn_install) { install(); return; }
	SetCtlValue(ctl, !GetCtlValue(ctl));
	count();
	draw_info();
}
static void update(void *w)
{
	if (w != win) return;
	SetPort(win);
	BeginUpdate(win);
	EraseRect(PORT_RECT(win));
	draw_all();
	EndUpdate(win);
}

int main(void)
{
	use_wne = tool_trap((short)0xA860) != tool_trap((short)0xA89F);
	setup_menus();
	find_places();
	list_groups();
	Rect s[SCR_MAX];
	scr_list(s);
	Rect b;
	b.left = (short)(s[0].left + (s[0].right - s[0].left - WIN_W) / 2);
	b.top = (short)(s[0].top + scr_mbar() + SCR_TITLE + 4);
	if (s[0].bottom - s[0].top > 480) b.top = (short)(b.top + (s[0].bottom - s[0].top - WIN_H) / 4);
	b.right = (short)(b.left + WIN_W); b.bottom = (short)(b.top + WIN_H);
	win = (void *)NewWindow(0, &b, pstr(pbuf, "Aurora68 Installer"), 1, 4 /* noGrowDocProc */, (void *)-1, 0, 0);
	SetPort(win);
	make_controls();
	count();
	EventRecord ev;
	while (!quit) {
		if (!next_event(&ev, fg ? 20 : 60)) continue;
		switch (ev.what) {
		case mouseDown: {
			void *w = 0;
			int part = FindWindow(pt_long(ev.where), &w);
			if (part == inMenuBar) { fix_menus(); do_menu(MenuSelect(pt_long(ev.where))); }
			else if (part == inSysWindow) SystemClick(&ev, w);
			else if (part == inDrag) DragWindow(w, pt_long(ev.where), RGN_BBOX(LM_GRAYRGN));
			else if (part == inContent) { if (w != FrontWindow()) SelectWindow(w); else if (w == win) click(ev.where); }
			break;
		}
		case keyDown: case autoKey: {
			int c = (int)(ev.message & charCodeMask);
			if (ev.modifiers & cmdKey) { fix_menus(); do_menu(MenuKey(c)); }
			else if ((c == 0x0D || c == 0x03) && src_root) {
				HiliteControl(btn_install, 1); unsigned long t = LM_TICKS + 8; while (LM_TICKS < t) { } HiliteControl(btn_install, 0);
				install();
			}
			break;
		}
		case updateEvt: update((void *)ev.message); break;
		case diskEvt: disk_event(&ev); break;
		case osEvt:
			if (((unsigned long)ev.message >> 24) == suspendResumeMessage) fg = ev.message & resumeFlag;
			break;
		}
	}
	return 0;
}
