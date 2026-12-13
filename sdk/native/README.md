# Native ARM code from the Mac (sdk/native)

A classic Mac OS program on Aurora68 can hand work to the Pi's ARM core: its own C code, compiled for
AArch64, called like a Toolbox routine. Aurora68 Native Demo (`mac/native/`) runs the same Mandelbrot code on
both: in QEMU the ARM half is about seven times as fast as the 68k under the JIT, and the gap is larger on a
real Pi, where the kernel's 68k emulation pays for every memory access a native loop does not.

This is stage 1: the ARM code runs **on core 0, the core that runs the 68k, and the 68k waits** for it. A call
is synchronous, like a trap: nothing else on the Mac runs (no interrupts, no VBL tasks, no sound callbacks)
until it returns. Keep calls short, a fraction of a second, or split long work into several calls.

| File | What |
|---|---|
| `a68native.h` | The Mac side, header only: `A68NativeAvailable`, `A68NativeLoad`, `A68NativeCall`, `A68NativeCallv`, `A68NativeFree`, `A68NativeInfo`. Any 68k C compiler: GCC (`mac/c`, Retro68), THINK C, MPW C, CodeWarrior |
| `a68arm.h` | The ARM side: `A68_MAIN(env, sel, a)`, the entry point; `A68Env` (log, microseconds, Mac pointers) |
| `a68arm.ld` | The ARM image's link: everything at 0 |
| `a68arm_rt.c` | `memcpy`, `memset`, `memmove`, `memcmp`: the library routines GCC calls by itself |
| `mkblob.py` | The linked ELF as an ARM image (and, with `--c`, as a C array to put in a program) |

The **Aurora68 Native** extension must be in the System Folder: at startup it checks that the kernel offers
native calls and installs the Gestalt selector `'a68n'`. Without it (or on another Mac, in Classic Mode, or
with `mac.native=off` or `mac.mmu=full` in cmdline.txt) `A68NativeAvailable()` is false, and the program uses
its 68k code.

## The ARM half

```c
#include "a68arm.h"

A68_MAIN(env, sel, a)                 /* env, the selector, the arguments a[0]..a[5] */
{
    switch (sel) {
    case 1: {                         /* invert(buffer, length) */
        uint8_t *p = a68_mac(env, a[0], a[1]);
        if (!p) return A68_BAD_ADDRESS;
        for (uint32_t i = 0; i < a[1]; i++) p[i] = ~p[i];
        return 0;
    }
    }
    return A68_BAD_SELECTOR;
}
```

- **Mac pointers** arrive as 32-bit numbers. `a68_mac(env, address, length)` turns one into an ARM pointer if
  the whole range is the Mac's RAM in one piece (a `NewPtr` block, a locked handle's block, a screen buffer in
  RAM); it returns NULL otherwise. 24-bit addresses are fine.
- **Byte order:** the Pi runs big-endian, as the 68k does: Mac data needs no swapping.
- **Sizes:** a Mac `long` is `uint32_t` here (an ARM `long` is 64 bits). A Mac `int` is 32 bits with GCC and 16
  with THINK C. Use the `stdint.h` types in anything both sides read. `double` is the same on both (the 68881's
  64-bit format); `extended` and `long double` are not, and there is no library for `long double` on the ARM.
- **What it may use:** its own code and data, a stack of 256 KB, the Mac's RAM through `a68_mac`, and `env`:
  `env->log(fmt, ...)` writes a line to the Pi's log (printf's `%d %u %x %s %p %c`), `env->micros()` is a
  microsecond clock. Floating point and NEON work. There is no libc, no `malloc` (use a buffer from the Mac),
  and no constructors.
- **Faults:** a bad pointer or an undefined instruction ends the call with `a68nErrFault` (-6) on the Mac and a
  line in the Pi's log with the fault's address and its offset in the image; the Mac goes on and the image stays
  loaded. The code runs with the kernel's privileges: a stray write into memory that *is* mapped (the kernel's
  own, the Mac's) is not caught. Test on the testbed first.
- **State:** static variables keep their values from one call to the next until the image is freed. The BSS
  is zeroed when the image is loaded.

Build (the Linux cross compiler, as the kernel's build uses):

```bash
aarch64-linux-gnu-gcc -mbig-endian -march=armv8-a -O2 -ffreestanding -fno-pic -fno-pie -mcmodel=small \
    -mno-outline-atomics -fno-stack-protector -fno-asynchronous-unwind-tables -I sdk/native -c invert.c
```

```bash
aarch64-linux-gnu-gcc -mbig-endian -march=armv8-a -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns \
    -fno-pic -fno-pie -I sdk/native -c sdk/native/a68arm_rt.c
```

```bash
aarch64-linux-gnu-ld -EB -T sdk/native/a68arm.ld --emit-relocs --no-warn-rwx-segments -o invert.elf invert.o a68arm_rt.o
```

```bash
python3 sdk/native/mkblob.py invert.elf -o invert.armc --c invert_armc invert_armc.h
```

`mkblob.py` refuses an ELF whose relocations need more than the load address added to 64-bit words (built
`-fpic`, or with `-mcmodel=large`), and says which. The `.armc` file can go into the program as a resource
(`'ARMc'` by convention: `GetResource`, `HLock`, `A68NativeLoad(*h, GetHandleSize(h), &handle)`) or, with
`--c`, be compiled into it as a byte array, as the demo does.

## The Mac half

```c
#include "a68native.h"
#include "invert_armc.h"

A68NHandle h;
unsigned long r;
if (A68NativeAvailable() && A68NativeLoad(invert_armc, sizeof invert_armc, &h) == a68nOK) {
    A68NativeCall(h, 1, (unsigned long)buffer, length, 0, 0, &r);
    A68NativeFree(h);
} else {
    /* the 68k code */
}
```

`A68NativeLoad` copies the image to the Pi: the Mac's copy can be released at once. Loading the same image
again (from another program, or after a restart of the program) gives a handle to the copy already there, so
pair every Load with a Free. `A68NativeCallv` takes six arguments and returns the full 64-bit result and the
time the ARM code ran, measured by the kernel. Images stay on the Pi until freed or until the Pi restarts: a
program that quits without `A68NativeFree` leaves its image behind (up to 64 images, 16 MB in all).

## How it works

`psmac_native.h` in the kernel is the reference. The kernel leaves one page of the slot-9 window
(`PSMB_OFF_NATIVE`: $F905F000 in 32-bit mode, $0095F000 in 24-bit mode) out of the 68k's map, so a store to it
traps to core 0. The Mac stores the address of a 64-byte parameter block there; the kernel reads the block,
does the operation (load, call, free, info) and writes its answer back before the store completes. A load
copies the image into the kernel's own memory at a 4 KB boundary (the Mac's RAM is never executable for the
kernel), adds the load address to the words `mkblob.py` listed, and cleans the caches over it. A call saves every
ARM register the kernel and the 68k's JIT keep values in (all of them, with the SIMD registers, FPCR and FPSR),
switches to the image's own stack and calls `a68_main`; an exception in the image returns to the kernel through
the same saved state. docs/08 item 192 has the details and what was tested.

Later stages, not done: calls that run on another core while the 68k goes on (core 1 or core 3, with a
completion the Mac can poll or wait on), and an ARM side that can call back into Mac routines.
