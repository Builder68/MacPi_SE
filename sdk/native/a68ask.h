/* a68ask.h - the asks of the SDK's C library (sdk/native/libc), shared by the ARM side (libc/a68libc.c) and the
 * Mac side (a68serve.h). MPL-2.0.
 *
 * The ARM code cannot reach the Mac's disks or its Memory Manager, so the C library asks the Mac (a68_ask in
 * a68arm.h, A68NativeStart/Resume in a68native.h): mkdual.py --libc makes the Mac half answer these with
 * a68serve.h. Paths, file data and text go through one buffer in the Mac's RAM, the box, which the Mac allocates
 * at the first ask and keeps until NAME_dual_stop(). Every answer is a 32-bit word; A68ASK_FAIL means it failed.
 * Codes 'A6..' belong to the SDK; a program's own asks may use any other code (NAME_dual_on_ask in mkdual.py). */
#ifndef A68ASK_H
#define A68ASK_H

#define A68_SDK_VERSION 111             /* 1.1.1 */

#define A68ASK_FAIL   0xFFFFFFFFUL
#define A68ASK_BOX    0x41364258UL      /* 'A6BX' -> the Mac address of the box (struct A68AskBox) */
#define A68ASK_OPEN   0x41364F50UL      /* 'A6OP' a0 = A68O_*; path in box.path -> a file number; box.value = its length */
#define A68ASK_READ   0x41365244UL      /* 'A6RD' a0 = file, a1 = position, a2 = bytes (<= box.size) -> bytes read into box.data */
#define A68ASK_WRITE  0x41365752UL      /* 'A6WR' a0 = file, a1 = position, a2 = bytes from box.data -> bytes written */
#define A68ASK_CLOSE  0x4136434CUL      /* 'A6CL' a0 = file -> 0 */
#define A68ASK_DELETE 0x4136444CUL      /* 'A6DL' path in box.path -> 0 */
#define A68ASK_MEMORY 0x41364D4DUL      /* 'A6MM' a0 = bytes -> the Mac address of a new block (freed by NAME_dual_stop) */

/* A68ASK_OPEN's a0: how, | A68O_TEXT for a text file (created as TEXT for SimpleText) */
#define A68O_READ   0                   /* the file must exist */
#define A68O_WRITE  1                   /* created if missing, emptied */
#define A68O_APPEND 2                   /* created if missing */
#define A68O_UPDATE 3                   /* read and write, the file must exist ("r+") */
#define A68O_TEXT   0x100

/* Paths are Mac partial paths from the program's folder (":Data:level1") or full paths ("Disk:Folder:file");
   the C library turns "data/level1", "./x" and "../x" into these. */
#if defined(__aarch64__) || defined(__LP64__)
typedef unsigned int a68_u32;           /* a Mac long */
#else
typedef unsigned long a68_u32;
#endif
#define A68BOX_DATA 32768UL
struct A68AskBox {
    a68_u32 value;                      /* A68ASK_OPEN's length */
    a68_u32 size;                       /* the bytes of data (A68BOX_DATA) */
    char path[256];
    unsigned char data[A68BOX_DATA];
};
#if defined(__GNUC__)
_Static_assert(sizeof(struct A68AskBox) == 264 + A68BOX_DATA, "A68AskBox");
#endif

#endif
