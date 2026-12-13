/* a68serve.h - the Mac side of the SDK C library's asks (a68ask.h): files through the File Manager, memory from
 * the Memory Manager. MPL-2.0. Header only, like a68native.h: GCC (inline traps), or THINK C, MPW C and
 * CodeWarrior with the Universal Headers (PBHOpenSync...; with older headers define those as PBHOpen(pb, false)).
 *
 * mkdual.py --libc puts it in NAME_dual.c, so a program normally never calls it. By hand:
 *
 *     static A68Serve srv;
 *     short st = A68NativeStart(&b, h, sel, args, n), mine;
 *     while (st == a68nAsks)
 *         st = A68NativeResume(&b, A68ServeAsk(&srv, b.resultLo, b.arg, &mine));
 *     ...
 *     A68ServeEnd(&srv);           // closes its files, frees the box and the memory it gave out
 *
 * Paths are from the folder that was the default one at the first ask (the program's own, when it was opened from
 * the Finder). Files the ARM side creates are TEXT/ttxt (SimpleText) in text mode, else '????'. */
#ifndef A68SERVE_H
#define A68SERVE_H
#include "a68ask.h"

#if defined(__GNUC__)
#define A68S_FN static __attribute__((unused))
#else
#define A68S_FN static
#endif

#define A68S_FILES 16
typedef struct A68Serve {
    struct A68AskBox *box;
    void *mem;                          /* the blocks given out, each starting with the address of the one before */
    long refs[A68S_FILES];              /* the open files' refNums (0: free; [0] never used) */
    long dir;                           /* the folder paths start from */
    short vref, ready;
} A68Serve;

#if defined(A68N_TEST_TRANSPORT)
/* tests on Linux (sdk/native/test): the program supplies the "Mac RAM" blocks; files are POSIX files */
#include <fcntl.h>
#include <unistd.h>
void *a68s_test_newptr(unsigned long size);
A68S_FN void *A68S_NewPtr(unsigned long size) { return a68s_test_newptr(size); }
A68S_FN void A68S_DisposePtr(void *p) { (void)p; }
#elif defined(__GNUC__) && defined(__m68k__)
A68S_FN void *A68S_NewPtr(unsigned long size)
{
    void *p;
    __asm__ volatile("move.l %1,%%d0\n\t.short 0xA11E\n\tmove.l %%a0,%0"
                     : "=g"(p) : "g"(size) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");
    return p;
}
A68S_FN void A68S_DisposePtr(void *p)
{
    __asm__ volatile("move.l %0,%%a0\n\t.short 0xA01F" : : "g"(p) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");
}
/* the File Manager's calls take a parameter block in A0 and answer in D0 */
#define A68S_PB(name, word)                                                                                     \
    A68S_FN short name(void *pb)                                                                                \
    {                                                                                                           \
        short r;                                                                                                \
        __asm__ volatile("move.l %1,%%a0\n\t.short " #word "\n\tmove.w %%d0,%0"                                 \
                         : "=d"(r) : "g"(pb) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");                   \
        return r;                                                                                               \
    }
A68S_PB(A68S_HOpen, 0xA200)
A68S_PB(A68S_Read, 0xA002)
A68S_PB(A68S_Write, 0xA003)
A68S_PB(A68S_Close, 0xA001)
A68S_PB(A68S_GetEOF, 0xA011)
A68S_PB(A68S_SetEOF, 0xA012)
A68S_PB(A68S_HCreate, 0xA208)
A68S_PB(A68S_HDelete, 0xA209)
A68S_PB(A68S_HGetFInfo, 0xA20C)
A68S_PB(A68S_HSetFInfo, 0xA20D)
A68S_PB(A68S_HGetVol, 0xA214)
A68S_PB(A68S_FlushVol, 0xA013)
#else
#include <Memory.h>
#include <Files.h>
A68S_FN void *A68S_NewPtr(unsigned long size) { return NewPtr((Size)size); }
A68S_FN void A68S_DisposePtr(void *p) { DisposePtr((Ptr)p); }
A68S_FN short A68S_HOpen(void *pb) { return PBHOpenSync((HParmBlkPtr)pb); }
A68S_FN short A68S_Read(void *pb) { return PBReadSync((ParmBlkPtr)pb); }
A68S_FN short A68S_Write(void *pb) { return PBWriteSync((ParmBlkPtr)pb); }
A68S_FN short A68S_Close(void *pb) { return PBCloseSync((ParmBlkPtr)pb); }
A68S_FN short A68S_GetEOF(void *pb) { return PBGetEOFSync((ParmBlkPtr)pb); }
A68S_FN short A68S_SetEOF(void *pb) { return PBSetEOFSync((ParmBlkPtr)pb); }
A68S_FN short A68S_HCreate(void *pb) { return PBHCreateSync((HParmBlkPtr)pb); }
A68S_FN short A68S_HDelete(void *pb) { return PBHDeleteSync((HParmBlkPtr)pb); }
A68S_FN short A68S_HGetFInfo(void *pb) { return PBHGetFInfoSync((HParmBlkPtr)pb); }
A68S_FN short A68S_HSetFInfo(void *pb) { return PBHSetFInfoSync((HParmBlkPtr)pb); }
A68S_FN short A68S_HGetVol(void *pb) { return PBHGetVolSync((WDPBPtr)pb); }
A68S_FN short A68S_FlushVol(void *pb) { return PBFlushVolSync((ParmBlkPtr)pb); }
#endif

#if !defined(A68N_TEST_TRANSPORT)
/* the parameter blocks as bytes, so that every compiler lays them out alike (Inside Macintosh IV and Files) */
#define A68S_W(pb, o) (*(short *)((char *)(pb) + (o)))
#define A68S_L(pb, o) (*(long *)((char *)(pb) + (o)))
#define A68S_P(pb, o) (*(void **)((char *)(pb) + (o)))
#define A68S_RESULT 16
#define A68S_NAME   18
#define A68S_VREF   22
#define A68S_REFNUM 24
#define A68S_PERM   27      /* a byte */
#define A68S_MISC   28      /* GetEOF/SetEOF: the length; HGetFInfo: ioFDirIndex (a short) */
#define A68S_BUFFER 32      /* HGetFInfo: fdType at 32, fdCreator at 36; HGetVol: ioWDVRefNum (a short) */
#define A68S_REQ    36
#define A68S_ACT    40
#define A68S_POSMODE 44
#define A68S_POSOFF 46
#define A68S_DIRID  48      /* HOpen, HCreate...: ioDirID; HGetVol: ioWDDirID */

A68S_FN void A68S_Clear(void *pb)
{
    short i;
    for (i = 0; i < 32; i++)
        ((long *)pb)[i] = 0;
}

/* the box's path as a Pascal string, and a block naming it in the paths' folder */
A68S_FN void A68S_Named(A68Serve *s, void *pb, unsigned char *name)
{
    short n = 0;
    while (n < 255 && s->box->path[n])
        name[n + 1] = (unsigned char)s->box->path[n], n++;
    name[0] = (unsigned char)n;
    A68S_Clear(pb);
    A68S_P(pb, A68S_NAME) = name;
    A68S_W(pb, A68S_VREF) = s->vref;
    A68S_L(pb, A68S_DIRID) = s->dir;
}
#endif

/* answers one ask; *mine is 0 when the code is not the SDK's (the program's own asks) */
A68S_FN unsigned long A68ServeAsk(A68Serve *s, unsigned long code, const unsigned long *a, short *mine)
{
    short i;
#if !defined(A68N_TEST_TRANSPORT)
    long pb[32];
    unsigned char name[256];
#endif
    *mine = 1;
    if (!s->ready) {
        for (i = 0; i < A68S_FILES; i++)
            s->refs[i] = 0;
        s->box = 0;
        s->mem = 0;
        s->vref = 0;
        s->dir = 0;
#if !defined(A68N_TEST_TRANSPORT)
        A68S_Clear(pb);
        if (A68S_HGetVol(pb) == 0) {
            s->vref = A68S_W(pb, A68S_BUFFER);
            s->dir = A68S_L(pb, A68S_DIRID);
        }
#endif
        s->ready = 1;
    }
    switch (code) {
    case A68ASK_BOX:
        if (!s->box) {
            s->box = (struct A68AskBox *)A68S_NewPtr(sizeof(struct A68AskBox));
            if (!s->box)
                return A68ASK_FAIL;
            s->box->value = 0;
            s->box->size = A68BOX_DATA;
            s->box->path[0] = 0;
        }
        return (unsigned long)s->box;
    case A68ASK_MEMORY: {
        char *p;
        if (a[0] > 0x7FFFFFF0UL)
            return A68ASK_FAIL;
        p = (char *)A68S_NewPtr(a[0] + 8);
        if (!p)
            return A68ASK_FAIL;
        *(void **)p = s->mem;
        s->mem = p;
        return (unsigned long)(p + 8);
    }
    case A68ASK_OPEN: {
        unsigned long how = a[0] & 0xFF;
        if (!s->box)
            return A68ASK_FAIL;
        for (i = 1; i < A68S_FILES && s->refs[i]; i++)
            ;
        if (i >= A68S_FILES)
            return A68ASK_FAIL;
        s->box->path[255] = 0;
#if defined(A68N_TEST_TRANSPORT)
        {
            char path[260];
            short k = 0, j = 0;
            int fd;
            if (s->box->path[0] == ':')
                j = 1;
            for (; s->box->path[j] && k < 255; j++)
                path[k++] = s->box->path[j] == ':' ? '/' : s->box->path[j];
            path[k] = 0;
            fd = open(path, how == A68O_READ ? O_RDONLY : how == A68O_UPDATE ? O_RDWR
                          : how == A68O_WRITE ? O_RDWR | O_CREAT | O_TRUNC : O_RDWR | O_CREAT, 0644);
            if (fd < 0)
                return A68ASK_FAIL;
            s->refs[i] = fd + 1;
            s->box->value = (unsigned long)lseek(fd, 0, SEEK_END);
        }
#else
        if (how == A68O_WRITE || how == A68O_APPEND) {
            A68S_Named(s, pb, name);
            if (A68S_HCreate(pb) == 0) {
                A68S_Named(s, pb, name);
                if (A68S_HGetFInfo(pb) == 0) {
                    A68S_L(pb, A68S_BUFFER) = (a[0] & A68O_TEXT) ? 0x54455854L : 0x3F3F3F3FL;   /* 'TEXT', '????' */
                    A68S_L(pb, A68S_BUFFER + 4) = (a[0] & A68O_TEXT) ? 0x74747874L : 0x3F3F3F3FL; /* 'ttxt' */
                    A68S_L(pb, A68S_DIRID) = s->dir;    /* HGetFInfo left the file's number there */
                    A68S_W(pb, A68S_MISC) = 0;
                    A68S_HSetFInfo(pb);
                }
            }
        }
        A68S_Named(s, pb, name);
        ((char *)pb)[A68S_PERM] = how == A68O_READ ? 1 : 3;    /* fsRdPerm, fsRdWrPerm */
        if (A68S_HOpen(pb))
            return A68ASK_FAIL;
        s->refs[i] = A68S_W(pb, A68S_REFNUM);
        if (how == A68O_WRITE) {
            A68S_L(pb, A68S_MISC) = 0;
            A68S_SetEOF(pb);
        }
        s->box->value = A68S_GetEOF(pb) == 0 ? (unsigned long)A68S_L(pb, A68S_MISC) : 0;
#endif
        return (unsigned long)i;
    }
    case A68ASK_READ:
    case A68ASK_WRITE:
        if (!s->box || a[0] < 1 || a[0] >= A68S_FILES || !s->refs[a[0]] || a[2] > s->box->size)
            return A68ASK_FAIL;
#if defined(A68N_TEST_TRANSPORT)
        {
            long r = code == A68ASK_READ ? (long)pread((int)s->refs[a[0]] - 1, s->box->data, a[2], (off_t)a[1])
                                         : (long)pwrite((int)s->refs[a[0]] - 1, s->box->data, a[2], (off_t)a[1]);
            return r < 0 ? A68ASK_FAIL : (unsigned long)r;
        }
#else
        A68S_Clear(pb);
        A68S_W(pb, A68S_REFNUM) = (short)s->refs[a[0]];
        A68S_P(pb, A68S_BUFFER) = s->box->data;
        A68S_L(pb, A68S_REQ) = (long)a[2];
        A68S_W(pb, A68S_POSMODE) = 1;                   /* fsFromStart */
        A68S_L(pb, A68S_POSOFF) = (long)a[1];
        if (code == A68ASK_READ)
            A68S_Read(pb);                              /* eofErr: the bytes up to the end */
        else if (A68S_Write(pb) && !A68S_L(pb, A68S_ACT))
            return A68ASK_FAIL;
        return (unsigned long)A68S_L(pb, A68S_ACT);
#endif
    case A68ASK_CLOSE:
        if (a[0] >= 1 && a[0] < A68S_FILES && s->refs[a[0]]) {
#if defined(A68N_TEST_TRANSPORT)
            close((int)s->refs[a[0]] - 1);
#else
            A68S_Clear(pb);
            A68S_W(pb, A68S_REFNUM) = (short)s->refs[a[0]];
            A68S_Close(pb);
            A68S_Clear(pb);
            A68S_W(pb, A68S_VREF) = s->vref;
            A68S_FlushVol(pb);
#endif
            s->refs[a[0]] = 0;
        }
        return 0;
    case A68ASK_DELETE:
        if (!s->box)
            return A68ASK_FAIL;
#if defined(A68N_TEST_TRANSPORT)
        {
            char path[260];
            short k = 0, j = s->box->path[0] == ':';
            for (; s->box->path[j] && k < 255; j++)
                path[k++] = s->box->path[j] == ':' ? '/' : s->box->path[j];
            path[k] = 0;
            return unlink(path) ? A68ASK_FAIL : 0;
        }
#else
        A68S_Named(s, pb, name);
        return A68S_HDelete(pb) ? A68ASK_FAIL : 0;
#endif
    }
    *mine = 0;
    return A68ASK_FAIL;
}

/* closes the files the ARM side left open and frees the box and every block it was given */
A68S_FN void A68ServeEnd(A68Serve *s)
{
    short i;
    unsigned long none[3] = { 0, 0, 0 };
    short mine;
    if (!s->ready)
        return;
    for (i = 1; i < A68S_FILES; i++)
        if (s->refs[i]) {
            none[0] = (unsigned long)i;
            A68ServeAsk(s, A68ASK_CLOSE, none, &mine);
        }
    while (s->mem) {
        void *next = *(void **)s->mem;
        A68S_DisposePtr(s->mem);
        s->mem = next;
    }
    if (s->box)
        A68S_DisposePtr(s->box);
    s->box = 0;
    s->ready = 0;
}

#endif
