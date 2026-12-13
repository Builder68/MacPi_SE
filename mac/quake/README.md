# Aurora68 Quake

id Software's Quake (the WinQuake software renderer) running on the Pi's ARM core through Aurora68's native
calls (`sdk/native/README.md`), in an ordinary Mac window that can be resized and zoomed. The 68k runs the window,
the menus, the keyboard, the mouse and the files; the ARM image runs the whole game and asks the Mac for files
(`a68_ask`, kernel interface version 2).

Quake's code is GPL-2.0-or-later (`COPYING`), taken from id Software's Quake source at upstream commit
`bf4ac424` (`engine/`). Quake's game data (`id1/pak0.pak` and so on) is not included and must never be added
here: users bring their own, or the shareware episode.

| Path | What |
|---|---|
| `qmac.h` | What the ARM image and the Mac program share: the asks (open, read, write, close, mkdir), `struct qinit`, `struct qframe` (window size, depth, keys, mouse, palette) |
| `quake.c` | The Mac program, "Aurora68 Quake": the window, menus, keys (ADB key map), mouse capture, the file asks, the blit |
| `arm/quake_arm.c` | Quake's sys/vid/in layers on the ARM side and the image's entry point (selector 0 version, 1 init, 2 frame) |
| `arm/qlibc.c`, `arm/qmath.c`, `arm/qsetjmp.S`, `arm/include/` | The small C library the engine needs (strings, printf family, FILE over the asks, maths, setjmp) |
| `engine/` | WinQuake's files. Changes: 64-bit QuakeC strings (`PR_GetString`/`PR_SetEngineString`), large local arrays made `static` to fit the 256 KB native stack |
| `test/qhost.c` | Runs the ARM image under `qemu-aarch64_be` with a fake kernel: frames, resizes, depths, a PPM of the last frame and the deepest stack use |

Build: `make -C mac quake` gives `build/Aurora68-Quake.bin` (MacBinary). The window opens on the deepest screen of
256 colours or more; the program wants a 40 MB partition (Quake's heap of 8 to 24 MB and the picture buffers).

Test on Linux (from `mac/`):

```bash
make quake-test QDATA=DATADIR
```

It builds `build/qhost`, runs 300 frames at 640 x 400 in 32 bits, resizes to 800 x 500 half-way, writes the last frame
to `build/qhost.ppm` and prints the deepest stack use (it fails if that comes within 16 KB of the kernel's 256 KB).

DATADIR holds `id1/pak0.pak`. Not done: sound, the Palette Manager for 8-bit screens, an icon of its own.
