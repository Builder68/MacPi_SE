/* SPDX-License-Identifier: GPL-2.0-only
 * mac/browser/engine/plat_host.h - the host test's side of plat_host.c */
#ifndef PLAT_HOST_H
#define PLAT_HOST_H
#include <stdint.h>
#include "nsb.h"
nsb_addr host_register(int slot, void *p, uint32_t len);
extern int host_net_log;
uint64_t nsb_main(uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2);
#endif
