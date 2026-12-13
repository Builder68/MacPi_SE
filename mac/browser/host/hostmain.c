/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/host/hostmain.c - Aurora68 Browser's engine on Linux, as the Mac program drives it: frames with a
 * view, events and commands; the pictures written as PPM files. The network is the host's (plat_host.c).
 *
 *     nsbhost fonts.bin WIDTH HEIGHT [DEPTH] step...
 *
 * steps, in order:  go:URL   wait (until the page is loaded, 30 s at most)   shot:FILE.ppm   click:X,Y
 *                   key:TEXT   scroll:Y   back   reload   frames:N   copy (prints the selection)   find:TEXT
 *                   selectall   net-log
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "nsb.h"
#include "plat_host.h"

static struct nsb_frame *F;
static uint8_t *pixels;
static int W, H, D;
static nsb_addr a_frame;
static unsigned long frames, total_us;

static void run_frame(void)
{
	struct timespec t0, t1;
	F->now_ms = 0;
	F->time_unix = (nsb_u32)time(NULL);
	F->budget_ms = 100;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	nsb_main(NSB_FRAME, a_frame, 0, 0);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	frames++;
	total_us += (unsigned long)((t1.tv_sec - t0.tv_sec) * 1000000L + (t1.tv_nsec - t0.tv_nsec) / 1000);
	if (F->state & NSB_ST_TITLE) printf("title: %s\n", F->title);
	if (F->state & NSB_ST_URL) printf("url: %s\n", F->url_out);
	if (F->state & NSB_ST_STATUS && F->status[0]) printf("status: %s\n", F->status);
	if (F->state & NSB_ST_TEXT) printf("text: %s\n", F->text);
	if (F->state & NSB_ST_QUIT) { printf("engine stopped\n"); exit(1); }
	if (F->next_ms > 0 && F->nevents == 0)
		usleep(F->next_ms > 20 ? 20000 : F->next_ms * 1000);
}

static void shot(const char *name)
{
	FILE *f = fopen(name, "wb");
	int x, y;
	if (!f) { perror(name); return; }
	fprintf(f, "P6\n%d %d\n255\n", W, H);
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++) {
			uint8_t rgb[3];
			if (D == 32) {
				const uint8_t *p = pixels + ((size_t)y * W + x) * 4;
				/* the engine writes 0x00RRGGBB as a native 32-bit word */
				uint32_t v = *(const uint32_t *)p;
				rgb[0] = v >> 16; rgb[1] = v >> 8; rgb[2] = v;
			} else {
				int bit = pixels[(size_t)y * ((W + 15) / 16 * 2) + x / 8] & (0x80 >> (x & 7));
				rgb[0] = rgb[1] = rgb[2] = bit ? 0 : 255;
			}
			fwrite(rgb, 1, 3, f);
		}
	fclose(f);
	printf("shot: %s (extent %dx%d at %d,%d)\n", name, (int)F->extent_w, (int)F->extent_h, (int)F->sx, (int)F->sy);
}

static void wait_loaded(void)
{
	int quiet = 0;
	for (int i = 0; i < 3000; i++) {
		run_frame();
		if (!(F->state & NSB_ST_BUSY) && F->dirty_l >= F->dirty_r) {
			if (++quiet > 20) return;
		} else {
			quiet = 0;
		}
	}
	printf("wait: still loading after the time allowed\n");
}

static void add_event(uint32_t type, int x, int y, uint32_t key, uint32_t mods)
{
	struct nsb_event *e = &F->ev[F->nevents++];
	e->type = type; e->x = x; e->y = y; e->key = key; e->mods = mods;
}

int main(int argc, char **argv)
{
	FILE *ff;
	uint8_t *pack;
	long pack_len;
	uint64_t r;
	if (argc < 4) {
		fprintf(stderr, "usage: nsbhost fonts.bin W H [DEPTH] step...\n");
		return 2;
	}
	ff = fopen(argv[1], "rb");
	if (!ff) { perror(argv[1]); return 1; }
	fseek(ff, 0, SEEK_END);
	pack_len = ftell(ff);
	fseek(ff, 0, SEEK_SET);
	pack = malloc((size_t)pack_len);
	if (fread(pack, 1, (size_t)pack_len, ff) != (size_t)pack_len) return 1;
	fclose(ff);
	W = atoi(argv[2]);
	H = atoi(argv[3]);
	int argi = 4;
	D = 32;
	if (argc > 4 && (!strcmp(argv[4], "1") || !strcmp(argv[4], "32"))) { D = atoi(argv[4]); argi = 5; }
	setvbuf(stdout, NULL, _IOLBF, 0);
	F = calloc(1, sizeof *F);
	pixels = calloc((size_t)W * H, 4);
	a_frame = host_register(0, F, sizeof *F);
	F->version = NSB_VERSION;
	F->pixels = host_register(1, pixels, (uint32_t)(W * H * 4));
	F->rowbytes = D == 32 ? (nsb_u32)W * 4 : (nsb_u32)((W + 15) / 16 * 2);
	F->width = W;
	F->height = H;
	F->depth = (nsb_u32)D;
	r = nsb_main(NSB_INIT, a_frame, host_register(2, pack, (uint32_t)pack_len), (uint32_t)pack_len);
	printf("init: %llu\n", (unsigned long long)r);
	if (r) return 1;
	for (; argi < argc; argi++) {
		char *s = argv[argi];
		if (!strncmp(s, "go:", 3)) {
			F->cmd = NSB_CMD_GO;
			snprintf(F->url, sizeof F->url, "%s", s + 3);
			run_frame();
		} else if (!strcmp(s, "wait")) {
			wait_loaded();
		} else if (!strncmp(s, "shot:", 5)) {
			shot(s + 5);
		} else if (!strncmp(s, "click:", 6)) {
			int x = atoi(s + 6), y = atoi(strchr(s, ',') + 1);
			add_event(NSB_EV_MOVE, x, y, 0, 0);
			add_event(NSB_EV_DOWN, x, y, 1, 0);
			run_frame();
			add_event(NSB_EV_UP, x, y, 0, 0);
			run_frame();
		} else if (!strncmp(s, "key:", 4)) {
			for (const char *k = s + 4; *k; k++) {
				uint32_t c = (uint32_t)(unsigned char)*k;
				if (c == '|') c = NSB_KEY_RETURN;
				add_event(NSB_EV_KEY, 0, 0, c, 0);
				run_frame();
			}
		} else if (!strncmp(s, "scroll:", 7)) {
			F->cmd = NSB_CMD_SCROLL;
			F->scroll_x = 0;
			F->scroll_y = atoi(s + 7);
			run_frame();
		} else if (!strcmp(s, "back")) {
			F->cmd = NSB_CMD_BACK;
			run_frame();
		} else if (!strcmp(s, "reload")) {
			F->cmd = NSB_CMD_RELOAD;
			run_frame();
		} else if (!strncmp(s, "frames:", 7)) {
			for (int i = atoi(s + 7); i > 0; i--) run_frame();
		} else if (!strcmp(s, "copy")) {
			F->cmd = NSB_CMD_COPY;
			run_frame();
		} else if (!strcmp(s, "selectall")) {
			F->cmd = NSB_CMD_SELECT_ALL;
			run_frame();
		} else if (!strncmp(s, "find:", 5)) {
			F->cmd = NSB_CMD_FIND;
			snprintf(F->url, sizeof F->url, "%s", s + 5);
			run_frame();
		} else if (!strcmp(s, "net-log")) {
			host_net_log = 1;
		} else {
			fprintf(stderr, "unknown step %s\n", s);
		}
	}
	printf("frames: %lu, %lu ms in the engine\n", frames, total_us / 1000);
	nsb_main(NSB_QUIT, 0, 0, 0);
	return 0;
}
