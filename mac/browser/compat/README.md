# compat/: headers the SDK's C library does not have

NetSurf and its libraries are written for POSIX. On the Mac (the ARM image and the 68k build) the engine is
built against the Aurora68 Native SDK's C library (`sdk/native/libc`), which has the ISO C parts NetSurf needs
but not the POSIX ones. These headers fill the gap with what NetSurf actually uses; `engine/libc_extra.c` has
the functions behind them, and `engine/shadow-a68/utils/config.h` tells NetSurf which POSIX features it must do
without (it then uses its own versions, in `utils/utils.c`). GPL-2.0-only.
