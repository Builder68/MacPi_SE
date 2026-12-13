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
| `qmac.h` | What the ARM image and the Mac program share: the asks (open, read, write, close, mkdir), `struct qinit`, `struct qframe` (window size, depth, keys, mouse, palette), `struct qsound` (the sound ring) |
| `quake.c` | The Mac program, "Aurora68 Quake": the window, menus, keys (ADB key map), mouse capture, the file asks, the blit, the sound channel |
| `arm/quake_arm.c` | Quake's sys/vid/in/sound (`SNDDMA_*`) layers on the ARM side and the image's entry point (selector 0 version, 1 init, 2 frame) |
| `arm/qlibc.c`, `arm/qmath.c`, `arm/qsetjmp.S`, `arm/include/` | The small C library the engine needs (strings, printf family, FILE over the asks, maths, setjmp) |
| `engine/` | WinQuake's files. Changes: 64-bit QuakeC strings (`PR_GetString`/`PR_SetEngineString`), large local arrays made `static` to fit the 256 KB native stack, `S_Init` going on without sound when there is no ring (`snd_dma.c`) |
| `test/qhost.c` | Runs the ARM image under `qemu-aarch64_be` with a fake kernel: frames, resizes, depths, a PPM of the last frame and the deepest stack use; with `SOUND=file.wav` (or `SOUND8=`) it plays the sound ring as the Mac does into a WAV file |

## Sound

Quake's own mixer (`snd_dma.c`, `snd_mix.c`, `snd_mem.c`) runs on the ARM and writes into a ring of 16,384 frames in
the Mac's memory (`struct qsound`), 0.1 s ahead of what the Mac has played. The Mac plays the ring with the Sound
Manager's `SndPlayDoubleBuffer`, started before Quake: 16-bit stereo at 22,050 Hz when Gestalt says the Sound Manager
has 16-bit support (Sound Manager 3.0), 8-bit mono otherwise or when that is refused; no sound (as Quake's `-nosound`)
when neither plays. View > Sound is dimmed then.
The double-back procedure copies what Quake has mixed, 512 frames at a time, and plays silence for what it has not:
it never takes more than Quake mixed, so with Quake paused or in the background the Mac is silent and Quake's sound
clock waits. It runs at interrupt time, and on Aurora68 interrupts wait while the ARM code runs, so a frame longer
than the Sound Manager's queue (64 ms with Aurora68 Sound) can be heard as a gap. View > Sound turns it off and on.

Tested in the QEMU testbed (System 7.1, Sound Manager 3.0, `mac.audiodump=`): with Aurora68 Sound, Quake's demo
sounds reach the output in stereo with no gaps but the demo's own pauses. Without it, on the IIci's ASC, the Sound
Manager takes the double buffer but the testbed's ASC never asks for the next one, so Quake runs silent there; on
real hardware that path is untried. `_SoundDispatch`'s selector for `SndPlayDoubleBuffer` is `$00200008` (the low
word is the package: 8 the Sound Manager itself, `$18` its component calls).

Build: `make -C mac quake` gives `build/Aurora68-Quake.bin` (MacBinary). The window opens on the deepest screen of
256 colours or more; the program wants a 40 MB partition (Quake's heap of 8 to 24 MB and the picture buffers).

Test on Linux (from `mac/`):

```bash
make quake-test QDATA=DATADIR
```

It builds `build/qhost`, runs 300 frames at 640 x 400 in 32 bits, resizes to 800 x 500 half-way, writes the last frame
to `build/qhost.ppm` and prints the deepest stack use (it fails if that comes within 16 KB of the kernel's 256 KB).

DATADIR holds `id1/pak0.pak`. `make quake-test` also runs 300 frames with `SOUND=build/qhost.wav` and fails if Quake
mixed less than half of what the Mac played or only silence. Not done: the Palette Manager for 8-bit screens, an icon
of its own, music from the CD.
