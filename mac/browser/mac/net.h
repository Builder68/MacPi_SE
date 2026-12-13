/* SPDX-License-Identifier: MPL-2.0
 * mac/browser/mac/net.h - Aurora68 Browser's network (net.c): the engine's NSB_ASK_* answered over MacTCP. */
#ifndef BROWSER_NET_H
#define BROWSER_NET_H
#include <stdint.h>
struct A68AskBox;
int net_init(struct A68AskBox *box);            /* 0: no MacTCP (net_why() says so) */
const char *net_why(void);
uint32_t net_ask(uint32_t code, uint32_t a0, uint32_t a1);   /* 0xFFFFFFFF: not a network ask */
void net_close_all(void);
#endif
