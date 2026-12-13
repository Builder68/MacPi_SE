/* SPDX-License-Identifier: MPL-2.0
 *
 * psmac_native.c - native ARM calls from the Macintosh, on core 0 (13 December 2026, docs/08 item 192).
 *
 * The interface is in psmac_native.h. How a call runs:
 *
 *   1. The Mac writes a parameter block's address to the native page of the slot-9 window. The page is left out of
 *      the 68k's map (psmac_mmu.c, pi_phys), so the store is a data abort on core 0; SYSHandler emulates it through
 *      psmac_bus_write -> psmac_io_write, which hands it to psmac_native_access below. The 68k is stopped at that
 *      store until we return, which is what "the 68k waits" means: nothing else on core 0 runs meanwhile, and the
 *      exception has masked the interrupts.
 *   2. LOAD copies an ARM image out of the Mac's RAM into the kernel's own heap (Mac RAM is mapped for EL0, which
 *      makes it never executable at EL1), at a 4 KiB boundary so that the image's ADRP pairs stay right, applies its
 *      relocations, cleans the data cache and invalidates the instruction cache over it.
 *   3. CALL enters the image through a68n_enter: every general register, the whole SIMD/FP file, FPCR, FPSR, SP,
 *      ELR_EL1 and SPSR_EL1 are kept in a68n_saved (the kernel is built with x12-x29 and v19-v26 fixed for the JIT,
 *      registers the image's compiler treats as its own), the call gets a stack of its own and FPCR = 0, and the
 *      result comes back in x0.
 *   4. A synchronous exception while the image runs (a bad pointer, an undefined instruction, a BRK) reaches
 *      SYSHandler on the current-EL vector; psmac_native_fault turns it into a return to a68n_recover, which
 *      restores what a68n_enter kept and gives A68N_E_FAULT. The Mac goes on; the image stays loaded.
 *
 * Off with mac.native=off, in Classic Mode (an accelerator card of 1990 had no ARM beside it) and with mac.mmu=full
 * (the 68k's map then belongs to the guest and the window's page is not ours to leave out).
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "support.h"
#include "tlsf.h"
#include "psmac.h"
#include "psmb.h"
#include "psmac_native.h"

const char *psmac_option(const char *key);                                      /* psmac_bus.c */
int psmac_classic_on(void);                                                     /* psmac_classic.c */
int psmac_mac_copy(uint32_t logical, void *buf, uint32_t len, int to_mac);      /* psmac_mbox.c */
uint8_t *psmac_mac_span(uint32_t logical, uint32_t len);                        /* psmac_mbox.c */
extern int psmac_mmu_full;

#define NATIVE_IMAGES     64u                    /* images loaded at once */
#define NATIVE_BYTES      (16u << 20)            /* their bytes together */
#define NATIVE_STACK      (256u << 10)           /* the stack an image runs on */
#define NATIVE_LONG_US    500000u                /* a call this long is logged: the Mac stood still for it */

struct native_image {
    uint8_t *base;                               /* in the kernel's heap, 4 KiB aligned; 0: a free slot */
    uint32_t bytes;                              /* size + bss */
    uint32_t entry;
    uint32_t crc, size;                          /* to know the same image loaded again */
    uint32_t users;                              /* LOADs not yet FREEd */
    uint16_t seq;                                /* in the handle, so that a stale one is refused */
    uint32_t calls, faults;
};

static struct native_image images[NATIVE_IMAGES];
static uint32_t images_bytes;
static int native_state = -1;                   /* -1 not decided yet, 0 off, 1 on */
static int32_t last_status;
static uint16_t next_seq = 1;
static uint32_t native_errors_logged;

volatile int psmac_native_depth;                /* 1 while an image runs: SYSHandler asks psmac_native_fault */
static uint64_t native_fault_esr, native_fault_far, native_fault_elr;
static struct native_image *native_running;

/* what a68n_enter keeps: x0-x30, sp, q0-q31, fpcr, fpsr, elr_el1, spsr_el1 */
uint64_t a68n_saved[32 + 64 + 4] __attribute__((aligned(16)));
static uint8_t native_stack[NATIVE_STACK] __attribute__((aligned(16)));

uint64_t a68n_enter(uintptr_t entry, const struct a68n_env *env, uint32_t sel, const uint32_t *args, void *stack_top);
extern char a68n_recover[];

/* The trampoline. a68n_saved: x0..x30 at 8*n, sp at 248, q0..q31 at 256 + 16*n, fpcr 768, fpsr 776, elr 784,
   spsr 792. x16 and x17 are the only registers a caller in this kernel lets a function change without
   restoring them (x4-x11 are callee-saved here, x12-x29 fixed), so they are the trampoline's scratch. */
__asm__(
"       .text                                   \n"
"       .balign 16                              \n"
"       .globl a68n_enter                       \n"
"a68n_enter:                                    \n"
"       adrp    x16, a68n_saved                 \n"
"       add     x16, x16, :lo12:a68n_saved      \n"
"       stp     x0, x1, [x16, #0]               \n"
"       stp     x2, x3, [x16, #16]              \n"
"       stp     x4, x5, [x16, #32]              \n"
"       stp     x6, x7, [x16, #48]              \n"
"       stp     x8, x9, [x16, #64]              \n"
"       stp     x10, x11, [x16, #80]            \n"
"       stp     x12, x13, [x16, #96]            \n"
"       stp     x14, x15, [x16, #112]           \n"
"       stp     x16, x17, [x16, #128]           \n"
"       stp     x18, x19, [x16, #144]           \n"
"       stp     x20, x21, [x16, #160]           \n"
"       stp     x22, x23, [x16, #176]           \n"
"       stp     x24, x25, [x16, #192]           \n"
"       stp     x26, x27, [x16, #208]           \n"
"       stp     x28, x29, [x16, #224]           \n"
"       mov     x17, sp                         \n"
"       stp     x30, x17, [x16, #240]           \n"
"       add     x17, x16, #256                  \n"
"       stp     q0, q1, [x17, #0]               \n"
"       stp     q2, q3, [x17, #32]              \n"
"       stp     q4, q5, [x17, #64]              \n"
"       stp     q6, q7, [x17, #96]              \n"
"       stp     q8, q9, [x17, #128]             \n"
"       stp     q10, q11, [x17, #160]           \n"
"       stp     q12, q13, [x17, #192]           \n"
"       stp     q14, q15, [x17, #224]           \n"
"       stp     q16, q17, [x17, #256]           \n"
"       stp     q18, q19, [x17, #288]           \n"
"       stp     q20, q21, [x17, #320]           \n"
"       stp     q22, q23, [x17, #352]           \n"
"       stp     q24, q25, [x17, #384]           \n"
"       stp     q26, q27, [x17, #416]           \n"
"       stp     q28, q29, [x17, #448]           \n"
"       stp     q30, q31, [x17, #480]           \n"
"       mrs     x17, fpcr                       \n"
"       str     x17, [x16, #768]                \n"
"       mrs     x17, fpsr                       \n"
"       str     x17, [x16, #776]                \n"
"       mrs     x17, elr_el1                    \n"
"       str     x17, [x16, #784]                \n"
"       mrs     x17, spsr_el1                   \n"
"       str     x17, [x16, #792]                \n"
"       msr     fpcr, xzr                       \n"
"       msr     fpsr, xzr                       \n"
"       mov     sp, x4                          \n"
"       mov     x17, x0                         \n"
"       mov     x16, x3                         \n"
"       mov     x0, x1                          \n"
"       mov     w1, w2                          \n"
"       ldp     w2, w3, [x16, #0]               \n"
"       ldp     w4, w5, [x16, #8]               \n"
"       ldp     w6, w7, [x16, #16]              \n"
"       mov     x29, xzr                        \n"
"       blr     x17                             \n"
"a68n_back:                                     \n"
"       adrp    x16, a68n_saved                 \n"
"       add     x16, x16, :lo12:a68n_saved      \n"
"       add     x17, x16, #256                  \n"
"       ldp     q0, q1, [x17, #0]               \n"
"       ldp     q2, q3, [x17, #32]              \n"
"       ldp     q4, q5, [x17, #64]              \n"
"       ldp     q6, q7, [x17, #96]              \n"
"       ldp     q8, q9, [x17, #128]             \n"
"       ldp     q10, q11, [x17, #160]           \n"
"       ldp     q12, q13, [x17, #192]           \n"
"       ldp     q14, q15, [x17, #224]           \n"
"       ldp     q16, q17, [x17, #256]           \n"
"       ldp     q18, q19, [x17, #288]           \n"
"       ldp     q20, q21, [x17, #320]           \n"
"       ldp     q22, q23, [x17, #352]           \n"
"       ldp     q24, q25, [x17, #384]           \n"
"       ldp     q26, q27, [x17, #416]           \n"
"       ldp     q28, q29, [x17, #448]           \n"
"       ldp     q30, q31, [x17, #480]           \n"
"       ldr     x17, [x16, #768]                \n"
"       msr     fpcr, x17                       \n"
"       ldr     x17, [x16, #776]                \n"
"       msr     fpsr, x17                       \n"
"       ldr     x17, [x16, #784]                \n"
"       msr     elr_el1, x17                    \n"
"       ldr     x17, [x16, #792]                \n"
"       msr     spsr_el1, x17                   \n"
"       ldr     x1, [x16, #8]                   \n"
"       ldp     x2, x3, [x16, #16]              \n"
"       ldp     x4, x5, [x16, #32]              \n"
"       ldp     x6, x7, [x16, #48]              \n"
"       ldp     x8, x9, [x16, #64]              \n"
"       ldp     x10, x11, [x16, #80]            \n"
"       ldp     x12, x13, [x16, #96]            \n"
"       ldp     x14, x15, [x16, #112]           \n"
"       ldp     x18, x19, [x16, #144]           \n"
"       ldp     x20, x21, [x16, #160]           \n"
"       ldp     x22, x23, [x16, #176]           \n"
"       ldp     x24, x25, [x16, #192]           \n"
"       ldp     x26, x27, [x16, #208]           \n"
"       ldp     x28, x29, [x16, #224]           \n"
"       ldp     x30, x17, [x16, #240]           \n"
"       mov     sp, x17                         \n"
"       ret                                     \n"
"       .globl a68n_recover                     \n"
"a68n_recover:                                  \n"
"       mov     x0, #-6                         \n"     /* A68N_E_FAULT, as the 64-bit result */
"       b       a68n_back                       \n"
);

/* ---- helpers ---- */

static uint32_t crc32_bytes(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xedb88320u & -(c & 1u));
    }
    return ~c;
}

static void *native_mac_ptr(uint32_t addr, uint32_t len)
{
    return psmac_mac_span(addr, len ? len : 1);
}

static uint64_t native_micros(void)
{
    return psmac_boot_now_us();
}

static const struct a68n_env native_env = {
    .version = 1,
    .mac_ram = 0,                                /* filled in per call */
    .log     = kprintf,
    .micros  = native_micros,
    .mac_ptr = native_mac_ptr,
};
static struct a68n_env call_env;

int psmac_native_enabled(void)
{
    if (native_state < 0) {
        const char *o = psmac_option("mac.native");
        native_state = !(o && o[0] == 'o' && o[1] == 'f') && !psmac_mmu_full;
        kprintf("[NATIVE] native ARM calls from the Mac: %s\n",
                native_state ? "on (core 0, the 68k waits)" : psmac_mmu_full ? "off (mac.mmu=full)" : "off (mac.native=off)");
    }
    return native_state && !psmac_classic_on();
}

static struct native_image *image_of(uint32_t handle)
{
    uint32_t i = (handle & 0xffu) - 1u;
    if (i >= NATIVE_IMAGES || !images[i].base || images[i].seq != (uint16_t)(handle >> 8)) return NULL;
    return &images[i];
}

/* ---- the operations ---- */

static int native_load(struct a68n_block *b)
{
    uint32_t addr = b->arg[0], len = b->arg[1];
    struct a68n_image h;

    if (len < sizeof(h) || len > NATIVE_BYTES) return A68N_E_IMAGE;
    if (psmac_mac_copy(addr, &h, sizeof(h), 0)) return A68N_E_ADDRESS;
    if (h.magic != A68N_IMAGE_MAGIC || h.version != 1 || h.header < sizeof(h) || h.header > len) return A68N_E_IMAGE;
    uint64_t need = (uint64_t)h.header + h.size + 4ull * h.relocs;
    if (need > len || h.entry >= h.size || (h.entry & 3u) || (uint64_t)h.size + h.bss > NATIVE_BYTES) return A68N_E_IMAGE;

    uint32_t bytes = h.size + h.bss;
    uint8_t *tmp = tlsf_malloc_aligned(tlsf, (bytes + 4095u) & ~4095u, 4096);
    if (!tmp) return A68N_E_MEMORY;
    if (psmac_mac_copy(addr + h.header, tmp, h.size, 0)) { tlsf_free(tlsf, tmp); return A68N_E_ADDRESS; }
    uint32_t crc = crc32_bytes(tmp, h.size);
    if (h.crc && crc != h.crc) { tlsf_free(tlsf, tmp); return A68N_E_IMAGE; }

    /* the same image again: one more user of the copy already here */
    for (uint32_t i = 0; i < NATIVE_IMAGES; i++) {
        if (images[i].base && images[i].crc == crc && images[i].size == h.size && images[i].bytes == bytes
            && images[i].entry == h.entry) {
            tlsf_free(tlsf, tmp);
            images[i].users++;
            b->handle = ((uint32_t)images[i].seq << 8) | (i + 1u);
            return A68N_OK;
        }
    }

    uint32_t slot = NATIVE_IMAGES;
    for (uint32_t i = 0; i < NATIVE_IMAGES; i++) if (!images[i].base) { slot = i; break; }
    if (slot == NATIVE_IMAGES || images_bytes + bytes > NATIVE_BYTES) { tlsf_free(tlsf, tmp); return A68N_E_MEMORY; }

    /* relocations: each names a 64-bit word in the image that holds an offset from its start */
    uint32_t roff = addr + h.header + h.size;
    for (uint32_t r = 0; r < h.relocs; r++) {
        uint32_t at;
        if (psmac_mac_copy(roff + 4u * r, &at, 4, 0)) { tlsf_free(tlsf, tmp); return A68N_E_ADDRESS; }
        if (h.size < 8u || (at & 7u) || at > h.size - 8u) { tlsf_free(tlsf, tmp); return A68N_E_IMAGE; }
        uint64_t *w = (uint64_t *)(tmp + at);
        *w += (uintptr_t)tmp;
    }
    memset(tmp + h.size, 0, h.bss);
    arm_flush_cache((uintptr_t)tmp, bytes);
    arm_icache_invalidate((uintptr_t)tmp, bytes);

    struct native_image *im = &images[slot];
    im->base = tmp; im->bytes = bytes; im->entry = h.entry; im->crc = crc; im->size = h.size;
    im->users = 1; im->calls = 0; im->faults = 0;
    im->seq = next_seq++; if (!next_seq) next_seq = 1;
    images_bytes += bytes;
    b->handle = ((uint32_t)im->seq << 8) | (slot + 1u);
    kprintf("[NATIVE] image %08x loaded: %u bytes of code and data, %u of bss, %u relocations, at %p\n",
            b->handle, h.size, h.bss, h.relocs, tmp);
    return A68N_OK;
}

static int native_free(struct a68n_block *b)
{
    struct native_image *im = image_of(b->handle);
    if (!im) return A68N_E_HANDLE;
    if (--im->users) return A68N_OK;
    kprintf("[NATIVE] image %08x freed after %u calls\n", b->handle, im->calls);
    images_bytes -= im->bytes;
    tlsf_free(tlsf, im->base);
    im->base = NULL;
    return A68N_OK;
}

static int native_call(struct a68n_block *b)
{
    struct native_image *im = image_of(b->handle);
    if (!im) return A68N_E_HANDLE;

    call_env = native_env;
    call_env.mac_ram = psmac_ram_size();
    native_running = im;
    im->calls++;

    uint64_t t0 = psmac_boot_now_us();
    psmac_native_depth = 1;
    uint64_t r = a68n_enter((uintptr_t)im->base + im->entry, &call_env, b->sel, b->arg, native_stack + NATIVE_STACK);
    int faulted = psmac_native_depth == 2;
    psmac_native_depth = 0;
    uint64_t us = psmac_boot_now_us() - t0;

    b->time_us = us > 0xffffffffull ? 0xffffffffu : (uint32_t)us;
    if (faulted) {
        im->faults++;
        kprintf("[NATIVE] image %08x selector %u stopped with an exception: ESR=%08x FAR=%p at image+%x; "
                "the Mac goes on\n", b->handle, b->sel, (uint32_t)native_fault_esr, (void *)native_fault_far,
                (uint32_t)(native_fault_elr - (uintptr_t)im->base));
        b->result_hi = 0xffffffffu; b->result_lo = (uint32_t)A68N_E_FAULT;
        return A68N_E_FAULT;
    }
    if (us >= NATIVE_LONG_US)
        kprintf("[NATIVE] image %08x selector %u ran %u ms; the Mac stood still for it\n", b->handle, b->sel,
                (uint32_t)(us / 1000u));
    b->result_hi = (uint32_t)(r >> 32); b->result_lo = (uint32_t)r;
    return A68N_OK;
}

static int native_info(struct a68n_block *b)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < NATIVE_IMAGES; i++) if (images[i].base) n++;
    b->arg[0] = A68N_VERSION; b->arg[1] = n; b->arg[2] = images_bytes;
    b->result_hi = 0; b->result_lo = psmac_native_enabled() ? A68N_INFO_ON : 0;
    return A68N_OK;
}

/* SYSHandler, on a synchronous exception at EL1 while an image runs: back to a68n_enter's caller */
int psmac_native_fault(uint64_t vector, uint64_t esr, uint64_t far, uint64_t elr)
{
    if (psmac_native_depth != 1 || (vector & 0x780u) != 0x200u) return 0;
    native_fault_esr = esr; native_fault_far = far; native_fault_elr = elr;
    psmac_native_depth = 2;
    __asm__ volatile("msr ELR_EL1, %0" :: "r"((uintptr_t)a68n_recover));
    return 1;
}

/* the native page's registers; 1 if the access was ours */
int psmac_native_access(uint32_t addr, int size, int write, uint32_t data, uint32_t *val)
{
    uint32_t reg = addr & 0xfffu;

    if (!write) {
        switch (reg) {
            case A68N_REG_ID:      *val = psmac_native_enabled() ? A68N_MAGIC : 0; break;
            case A68N_REG_VERSION: *val = A68N_VERSION; break;
            case A68N_REG_STATUS:  *val = (uint32_t)last_status; break;
            default:               *val = 0; break;
        }
        if (size == 1) *val >>= 24; else if (size == 2) *val >>= 16;
        return 1;
    }
    if (reg != A68N_REG_CALL || size != 4) return 1;
    if (psmac_native_depth) { last_status = A68N_E_OP; return 1; }

    struct a68n_block b;
    if (psmac_mac_copy(data, &b, sizeof(b), 0) || b.magic != A68N_MAGIC) { last_status = A68N_E_BLOCK; return 1; }

    int st;
    if (b.op == A68N_OP_INFO) st = native_info(&b);
    else if (!psmac_native_enabled()) st = A68N_E_OFF;
    else switch (b.op) {
        case A68N_OP_LOAD: st = native_load(&b); break;
        case A68N_OP_CALL: st = native_call(&b); break;
        case A68N_OP_FREE: st = native_free(&b); break;
        default:           st = A68N_E_OP; break;
    }
    b.status = (int16_t)st;
    last_status = st;
    if (st != A68N_OK && native_errors_logged < 32) {          /* for the program's author: the Mac sees only the number */
        native_errors_logged++;
        kprintf("[NATIVE] operation %u (handle %08x selector %u) from the block at %08x: status %d\n", b.op, b.handle,
                b.sel, data, st);
    }
    psmac_mac_copy(data, &b, sizeof(b), 1);
    return 1;
}
