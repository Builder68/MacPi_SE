# Aurora68 Browser

A web browser for the classic Mac OS: NetSurf's engine (HTML, CSS 2.1 and much of CSS 3, GIF and BMP pictures)
with BearSSL for HTTPS (TLS 1.2, certificates checked against Mozilla's list), in an ordinary Mac program with
a toolbar, an address field, scroll bars and the usual menus. It is built with the Aurora68 Native SDK as one
program with two engines:

- **on the Pi's ARM core** when the "Aurora68 Native" extension is there (Aurora68 on a Pi, native calls on): the
  engine is an ARM image (`build/arm/engine.bin`, the program's 'A68I' 128 resource) that the kernel runs on core 0
  while the 68k waits; it asks the Mac for memory and the network between calls (`a68_ask`). The window's title
  ends in "(ARM)".
- **on the 68k** everywhere else, on any Mac with System 7, a 68020 or better with a maths coprocessor and
  MacTCP (or Riptide): the same engine compiled for the 68k (`build/m68k/engine68k.o`) is linked into the program.
  The title ends in "(68k)". If the ARM engine ever stops (a fault, the 2-second limit), the program carries on with
  its 68k engine and loads the page again.

The network is the Mac's own: MacTCP's TCP driver (or Riptide's), its resolver ('dnrp' in MacTCP DNR) or Riptide's
`.IPP6` for names, up to ten connections at once (`mac/net.c`). Pictures are drawn in 32-bit colour and copied to
screens of 256 colours or more; on black-and-white Macs (and screens of 16 colours or fewer) the engine makes a
dithered 1-bit picture itself, with text drawn sharp in black or white like the Mac's own fonts.

| Path | What |
|---|---|
| `mac/browser.c` | The Mac program: window, toolbar, address field (TextEdit), scroll bars, menus, Find and About dialogs, pointer shapes, the engine on the ARM or the 68k |
| `mac/net.c` | The engine's network asks answered with MacTCP: resolver, connections, sending and receiving without blocking |
| `mac/crt0.s`, `mac/glue.s`, `mac/traps.txt` | The program's start (a 384 KB larger stack for the 68k engine) and the Toolbox calls beyond `mac/c/traps.txt` |
| `engine/nsb.h` | What the program and the engine share: selectors, the frame record, events, commands, the network asks |
| `engine/main.c` | The engine's entry point and NetSurf's window, the picture (32-bit, or dithered 1-bit) |
| `engine/http.c` | HTTP/1.1 and HTTPS fetcher for NetSurf over the asks (BearSSL, gzip, chunked, cookies, redirects, the privacy error page) |
| `engine/font.c`, `tools/mkfonts.py` | Liberation Sans, Serif and Mono drawn ahead of time at the sizes pages use, 16 levels of grey |
| `engine/plot.c`, `bitmap.c`, `schedule.c`, `stubs.c` | NetSurf's plotters, pictures, timers and the parts of its front-end interface the engine does not use |
| `engine/plat_a68.c`, `plat_host.c`, `libc_extra.c`, `m68k_rt.c`, `compat/`, `compat-m68k/` | The engine on the SDK's C library (ARM and 68k) and on Linux (tests) |
| `host/hostmain.c`, `test/` | Tests: the engine on Linux, the ARM image under `qemu-aarch64_be` (`test/armrun.sh`), the 68k engine under `qemu-m68k` (`test/m68krun.sh`), a local test site (`test/server.py`) |
| `res/welcome.html` | The start page |
| `sources.mk` | The NetSurf, libdom, libcss... files the engine compiles |

## Building

On Linux with `gcc`, `aarch64-linux-gnu-gcc`, `m68k-linux-gnu-gcc`, Python 3 with Pillow and the Liberation fonts
(`/usr/share/fonts/truetype/liberation`):

```bash
tools/fetch-deps.sh
make T=host
make app
```

`tools/fetch-deps.sh` downloads NetSurf 3.11 (netsurf-all), BearSSL 0.6, zlib 1.3.1, libpng 1.6.43 and the IJG's
jpeg 9f into `deps/` and checks each against its SHA-256. `make T=host` builds the Linux test program and the generated files. `make app` builds
both engines and `build/mac/Aurora68-Browser.bin`, a MacBinary file. Copy it to the Mac (for example with
`hcopy -m`); it wants a 24 MB partition (Get Info). The page's picture (4 bytes a pixel: 14 MB for a window
filling a 2560 x 1440 screen) goes into System 7's temporary memory, outside the partition, and the engine's heap
goes on there when the partition is full, so the Mac's free memory, not the partition, sets how big a window and how
long a page can be. Before, a large window said "Not enough memory for the page's picture".

## Testing

```bash
python3 -I test/server.py --port 8080 &      # a local test site on 127.0.0.1
build/host/nsbhost build/gen/fonts.bin 800 600 go:http://127.0.0.1:8080/ wait shot:/tmp/index.ppm
test/armrun.sh go:http://127.0.0.1:8080/ wait shot:/tmp/arm.ppm      # the ARM image, qemu-aarch64_be
test/m68krun.sh go:http://127.0.0.1:8080/ wait shot:/tmp/68k.ppm     # the 68k engine, qemu-m68k
```

`test/server.py` with `--tls-port`, `--cert` and `--key` also serves HTTPS; `make TEST_CA=ca.pem` builds test engines
(`engine-test.bin`, `engine68k-test.o`) that trust that authority as well. Those are for tests only: `make app` never
uses them.

On a Mac in Aurora68's QEMU testbed (`tools/run-solo.sh` with QEMU's `usb-net`), the program was tried on the ARM:
the start page, the test site at `http://10.0.2.2:8080/` (the host, through QEMU's user network), links, Back, and
HTTPS to the test server (the privacy page, then Proceed); and on the 68k (`mac.native=off`) the same pages. The
test site's index has a GIF, a BMP, a PNG with transparency and a JPEG (`--images DIR` with `img.gif`, `img.bmp`,
`img.png`, `img.jpg`); both engines draw all four under `armrun.sh` and `m68krun.sh`.

## Not done yet

JavaScript (NetSurf's is left out), downloads to disk, bookmarks, several windows or tabs,
printing, form fields' own Mac controls (NetSurf draws them). A page taken from NetSurf's cache (Back, Forward)
shows no padlock, as NetSurf keeps no certificate chain with it.

## Licences

The program as a whole is **GPL-2.0-only** (NetSurf's engine). The parts:

- NetSurf 3.11 and its libraries (libdom, libcss, libhubbub, libparserutils, libwapcaplet, libnsutils, libnspsl,
  libnsbmp, libnsgif, libutf8proc): GPL-2.0 (NetSurf) and MIT (the libraries; utf8proc MIT and Unicode). Downloaded
  by `tools/fetch-deps.sh`, not kept here.
- BearSSL 0.6: MIT. zlib 1.3.1: zlib licence. libpng 1.6.43 (reading only): the PNG Reference Library License
  version 2. jpeg 9f (decompression only): the Independent JPEG Group's licence; this program is based in part on
  the work of the Independent JPEG Group.
- Mozilla's list of certificate authorities, as NetSurf 3.11 carries it (`resources/ca-bundle`): MPL-2.0.
- Liberation fonts (drawn into the program's 'NSBF' resource): SIL Open Font Licence 1.1.
- This directory's own files: GPL-2.0-only, except `mac/net.c`, `mac/net.h`, `mac/browser.c` and `mac/macroman.h`, MPL-2.0
  like the rest of `mac/`.
