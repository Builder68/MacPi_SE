/* a68native.h - native ARM code from a classic Mac OS program on Aurora68 (sdk/native/README.md). MPL-2.0.
 *
 * Header only, for any 68k C compiler: GCC (the C kit in mac/c, Retro68), THINK C, MPW C, CodeWarrior.
 * Only "long" and "short" are used for the interface (THINK C's int is 16 bits), and every structure is
 * laid out the same by all of them.
 *
 *     A68NHandle h;
 *     unsigned long r;
 *     if (A68NativeAvailable() && A68NativeLoad(image, imageLength, &h) == a68nOK) {
 *         A68NativeCall(h, 1, (unsigned long)buffer, width, height, 0, &r);
 *         A68NativeFree(h);
 *     }
 *
 * The ARM code runs on the Pi's core 0, the core that runs the 68k, and the 68k waits for it: a call is
 * synchronous, like a trap. Its image is made by sdk/native/mkblob.py from C compiled for big-endian
 * AArch64 (a68arm.h), and can live in a resource ('ARMc' by convention), a data file or the program
 * itself. A68NativeAvailable is true only when the "Aurora68 Native" extension found the kernel's call
 * page at startup and installed the Gestalt selector 'a68n'; on any other Mac it is false and nothing
 * else here may be called.
 */
#ifndef A68NATIVE_H
#define A68NATIVE_H

#define a68nGestalt       0x6136386EL   /* 'a68n': the address of the kernel's call page, or no selector */
#define a68nBlockMagic    0x4136384EL   /* 'A68N' */

/* results (also the kernel's A68N_E_*) */
enum {
    a68nOK          = 0,
    a68nErrBlock    = -1,   /* the parameter block was not readable */
    a68nErrOp       = -2,   /* an operation the kernel does not know */
    a68nErrMemory   = -3,   /* no room on the Pi for the image */
    a68nErrImage    = -4,   /* not an ARM image (mkblob.py's), or damaged */
    a68nErrHandle   = -5,   /* no such image loaded */
    a68nErrFault    = -6,   /* the ARM code stopped with an exception (a bad pointer...): the Pi's log says where */
    a68nErrOff      = -7,   /* native calls are off: Classic Mode, mac.native=off or mac.mmu=full */
    a68nErrAddress  = -8,   /* the image is not in RAM */
    a68nErrTimeout  = -9,   /* the ARM code ran longer than the kernel allows (mac.native.limit, 2 s) and was stopped */
    a68nErrNone     = -99   /* no Aurora68 Native here */
};

enum { a68nOpInfo = 0, a68nOpLoad = 1, a68nOpCall = 2, a68nOpFree = 3 };

typedef unsigned long A68NHandle;

/* every call is a static function, so that the header is all a program needs; GCC is told not to mind the
   ones a program leaves unused */
#if defined(__GNUC__)
#define A68N_FN static __attribute__((unused))
#else
#define A68N_FN static
#endif

/* the parameter block the kernel reads and answers in, 64 bytes */
typedef struct A68NBlock {
    unsigned long magic;        /* a68nBlockMagic */
    unsigned short op;          /* a68nOp... */
    short status;               /* <- a68nOK or an error */
    unsigned long handle;       /* <- Load; -> Call, Free */
    unsigned long sel;          /* -> Call: the image's own selector */
    unsigned long arg[6];       /* -> Call: arguments; Load: arg[0] address, arg[1] length; <- Info: version, images, bytes */
    unsigned long resultHi;     /* <- Call: the 64-bit result */
    unsigned long resultLo;
    unsigned long timeMicros;   /* <- Call: how long the ARM code ran */
    unsigned long reserved[3];
} A68NBlock;
#if defined(__GNUC__)
_Static_assert(sizeof(A68NBlock) == 64 && __builtin_offsetof(A68NBlock, resultHi) == 40, "A68NBlock");
#endif

/* ---- finding the page ---- */

#if defined(__GNUC__) && defined(__m68k__)
/* Gestalt is a register-based trap ($A1AD): D0 the selector, A0 the answer, D0 the error */
A68N_FN unsigned long A68N_Page(void)
{
    static unsigned long page = 1;
    if (page == 1) {
        short err;
        long answer;
        __asm__ volatile("move.l %2,%%d0\n\t"
                         ".short 0xA1AD\n\t"
                         "move.l %%a0,%1\n\t"
                         "move.w %%d0,%0"
                         : "=d"(err), "=d"(answer) : "i"(a68nGestalt) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");
        page = err ? 0 : (unsigned long)answer;
    }
    return page;
}
#else
#include <Gestalt.h>
A68N_FN unsigned long A68N_Page(void)
{
    static unsigned long page = 1;
    if (page == 1) {
        long answer;
        page = Gestalt(a68nGestalt, &answer) ? 0 : (unsigned long)answer;
    }
    return page;
}
#endif

/* ---- the calls ---- */

/* hand a block to the kernel; it is answered when the store returns */
A68N_FN short A68N_Do(A68NBlock *b)
{
    unsigned long page = A68N_Page();
    if (!page)
        return a68nErrNone;
    b->magic = a68nBlockMagic;
    b->status = a68nErrBlock;
#if defined(__GNUC__)
    /* the store is the call, and the kernel answers in *b before it completes: GCC must be told, or it keeps the
       fields it has just written (status -1, handle 0) and never reads the answer */
    __asm__ volatile("move.l %1,(%0)" : : "a"(page), "r"(b) : "memory");
#else
    *(volatile unsigned long *)page = (unsigned long)b;
#endif
    return ((volatile A68NBlock *)b)->status;
}

A68N_FN short A68NativeAvailable(void)
{
    return A68N_Page() != 0;
}

/* the kernel's interface version (1), and whether calls are allowed now (not in Classic Mode) */
A68N_FN short A68NativeInfo(unsigned long *version, short *on)
{
    A68NBlock b = {0};
    short err;
    b.op = a68nOpInfo;
    err = A68N_Do(&b);
    if (version) *version = err ? 0 : b.arg[0];
    if (on) *on = !err && (b.resultLo & 1);
    return err;
}

/* copy an image (mkblob.py's output) to the Pi. The image may be freed or moved afterwards. Loading the
   same image again gives a handle to the copy already there, so every Load needs its Free. */
A68N_FN short A68NativeLoad(const void *image, long length, A68NHandle *handle)
{
    A68NBlock b = {0};
    short err;
    b.op = a68nOpLoad;
    b.arg[0] = (unsigned long)image;
    b.arg[1] = (unsigned long)length;
    err = A68N_Do(&b);
    *handle = err ? 0 : b.handle;
    return err;
}

/* the full call: up to six arguments, the 64-bit result and the time it took */
A68N_FN short A68NativeCallv(A68NHandle handle, unsigned long sel, const unsigned long *args, short nargs,
                            unsigned long *resultHi, unsigned long *resultLo, unsigned long *micros)
{
    A68NBlock b = {0};
    short i, err;
    b.op = a68nOpCall;
    b.handle = handle;
    b.sel = sel;
    for (i = 0; i < nargs && i < 6; i++)
        b.arg[i] = args[i];
    err = A68N_Do(&b);
    if (resultHi) *resultHi = b.resultHi;
    if (resultLo) *resultLo = b.resultLo;
    if (micros) *micros = b.timeMicros;
    return err;
}

/* the usual call: four arguments, a 32-bit result */
A68N_FN short A68NativeCall(A68NHandle handle, unsigned long sel, unsigned long a0, unsigned long a1,
                           unsigned long a2, unsigned long a3, unsigned long *result)
{
    unsigned long args[4];
    args[0] = a0; args[1] = a1; args[2] = a2; args[3] = a3;
    return A68NativeCallv(handle, sel, args, 4, 0, result, 0);
}

A68N_FN short A68NativeFree(A68NHandle handle)
{
    A68NBlock b = {0};
    b.op = a68nOpFree;
    b.handle = handle;
    return A68N_Do(&b);
}

#endif
