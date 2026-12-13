/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/schedule.c - NetSurf's timers for Aurora68 Browser: a list of callbacks with their times on the
 * engine's millisecond clock (it wraps after 49 days: times are compared by difference). Each frame runs what is
 * due (nsb_schedule_run), and stops at the frame's budget so the Mac gets its picture and its events.
 */
#include <stdlib.h>
#include "nsbeng.h"

struct cb {
	struct cb *next;
	uint32_t at;
	void (*fn)(void *p);
	void *p;
};
static struct cb *list;

static void unlink_cb(void (*fn)(void *p), void *p)
{
	struct cb **pp = &list;
	while (*pp) {
		struct cb *c = *pp;
		if (c->fn == fn && c->p == p) {
			*pp = c->next;
			free(c);
		} else {
			pp = &c->next;
		}
	}
}

nserror nsb_schedule(int t, void (*fn)(void *p), void *p)
{
	struct cb *c;
	unlink_cb(fn, p);
	if (t < 0)
		return NSERROR_OK;
	c = malloc(sizeof *c);
	if (!c)
		return NSERROR_NOMEM;
	c->at = nsb_ms() + (uint32_t)t;
	c->fn = fn;
	c->p = p;
	c->next = list;
	list = c;
	return NSERROR_OK;
}

int nsb_schedule_run(uint32_t until_ms)
{
	for (;;) {
		uint32_t now = nsb_ms();
		struct cb **pp, **due = NULL, *c;
		int32_t soonest = 0x7fffffff;
		for (pp = &list; *pp; pp = &(*pp)->next) {
			int32_t d = (int32_t)((*pp)->at - now);
			if (d <= 0 && (!due || (int32_t)((*pp)->at - (*due)->at) < 0))
				due = pp;
			if (d < soonest)
				soonest = d;
		}
		if (!list)
			return -1;
		if (!due)
			return soonest;
		if ((int32_t)(now - until_ms) >= 0)
			return 0;               /* more is due, but the frame's time is up */
		c = *due;
		*due = c->next;
		c->fn(c->p);
		free(c);
	}
}
