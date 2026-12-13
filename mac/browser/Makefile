# SPDX-License-Identifier: GPL-2.0-only
#
# mac/browser/Makefile - Aurora68 Browser's engine: NetSurf 3.11's core and libraries, BearSSL, zlib and the
# engine's own frontend (engine/), built three ways:
#
#   make T=host      build/host/nsbhost: the engine on this PC, drawing pages to .ppm files (tests)
#   make T=arm       build/arm/engine.bin: the ARM image the Mac app runs through Aurora68 Native
#   make T=m68k      build/m68k/engine.a: the same engine for the 68k, linked into the Mac app
#
# The sources are not in this repository: tools/fetch-deps.sh downloads and checks them into deps/
# (or set NSALL, ZLIB, BEARSSL to trees of your own).

T ?= host
DEPS ?= deps
NSALL ?= $(DEPS)/netsurf-all-3.11
ZLIB ?= $(DEPS)/zlib-1.3.1
BEARSSL ?= $(DEPS)/bearssl-0.6
PNG ?= $(DEPS)/libpng-1.6.43
JPEG ?= $(DEPS)/jpeg-9f
SDK ?= ../../sdk/native
GEN ?= build/gen
B := build/$(T)
PYTHON ?= python3
BRSSL ?= $(GEN)/brssl

include sources.mk

ZLIB_SRC := adler32.c crc32.c inflate.c inftrees.c inffast.c zutil.c
BEARSSL_SRC := $(shell cd $(BEARSSL)/src 2>/dev/null && find . -name '*.c' | sed 's|^\./||' | sort)
# libpng (reading, progressive) and the IJG JPEG library (decompression), for NetSurf's PNG and JPEG handlers
PNG_SRC := png.c pngerror.c pngget.c pngmem.c pngpread.c pngread.c pngrio.c pngrtran.c pngrutil.c pngset.c pngtrans.c
JPEG_SRC := jaricom.c jcomapi.c jdapimin.c jdapistd.c jdarith.c jdatasrc.c jdcoefct.c jdcolor.c jddctmgr.c jdhuff.c \
	jdinput.c jdmainct.c jdmarker.c jdmaster.c jdmerge.c jdpostct.c jdsample.c jerror.c jidctflt.c jidctfst.c \
	jidctint.c jmemmgr.c jmemnobs.c jquant1.c jquant2.c jutils.c
NS_SRC += netsurf/content/handlers/image/png.c netsurf/content/handlers/image/jpeg.c
PNGDEFS := -DPNG_ARM_NEON_OPT=0 -DPNG_MIPS_MSA_OPT=0 -DPNG_MIPS_MMI_OPT=0 -DPNG_POWERPC_VSX_OPT=0 -DPNG_INTEL_SSE_OPT=0 \
	-DPNG_LOONGARCH_LSX_OPT=0
ENGINE_SRC := main.c plot.c font.c bitmap.c schedule.c http.c stubs.c

NSLIBS := libwapcaplet libparserutils libhubbub libdom libcss libnsutils libnspsl libutf8proc libnsbmp libnsgif
LIBINC := $(foreach l,$(NSLIBS),-I$(NSALL)/$(l)/include) -I$(NSALL)/libutf8proc/include/libutf8proc -I$(GEN)/inc

DEFS := -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -D_BSD_SOURCE -D_DEFAULT_SOURCE -D_NETBSD_SOURCE \
	-DWITHOUT_ICONV_FILTER -DUTF8PROC_EXPORTS -DNSGIF_NAME=libnsgif -DNSGIF_VERSION=1.0.0 \
	-D_ALIGNED="__attribute__((aligned))"
NSDEFS := -DWITH_BMP -DWITH_GIF -DWITH_PNG -DWITH_JPEG -DWITH_UTF8PROC -DWITH_NSPSL -DSTMTEXPR=1 -DNETSURF_LOG_LEVEL=WARNING \
	-DNETSURF_UA_FORMAT_STRING=\"Mozilla/5.0\ \(%s\)\ NetSurf/%d.%d\ Aurora68\" \
	-DNETSURF_HOMEPAGE=\"resource:welcome.html\" \
	-DNETSURF_BUILTIN_LOG_FILTER=\"level:WARNING\" -DNETSURF_BUILTIN_VERBOSE_FILTER=\"level:VERBOSE\"
NSINC = $(SHADOW_A68) -Iengine/shadow -Iengine -I$(NSALL)/netsurf -I$(NSALL)/netsurf/include -I$(NSALL)/netsurf/content/handlers \
	-I$(NSALL)/netsurf/frontends -I$(SDK) -I$(ZLIB) -I$(BEARSSL)/inc -I$(PNG) -I$(JPEG) -Iengine/jpeg $(PNGDEFS)

ifeq ($(T),host)
CC := gcc
OPT ?= -O1 -g
TFLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS := -fsanitize=address,undefined
PLAT := engine/plat_host.c host/hostmain.c
BRDEFS := -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0
endif
ifeq ($(T),arm)
CC := aarch64-linux-gnu-gcc -mbig-endian
OPT ?= -Os
TFLAGS := -march=armv8-a -ffreestanding -nostdinc -isystem compat -isystem $(SDK)/libc/include \
	-isystem $(shell aarch64-linux-gnu-gcc -print-file-name=include) -I$(SDK) \
	-fno-pic -fno-pie -mcmodel=small -mno-outline-atomics -fno-stack-protector -fno-asynchronous-unwind-tables \
	-fno-unwind-tables -ffunction-sections -fdata-sections -fno-strict-aliasing -D__A68_NATIVE__
PLAT := engine/plat_a68.c engine/libc_extra.c
SHADOW_A68 := -Iengine/shadow-a68
BRDEFS := -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_RDRAND=0 \
	-DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_POWER8=0 -DBR_LOMUL=0 -DBR_64=1
endif
ifeq ($(T),m68k)
CC := m68k-linux-gnu-gcc
OPT ?= -O2
# the Mac's code: A5 is the application's globals, never touched; 68020 with an FPU (Aurora68's 68k has one)
TFLAGS := -m68020 -ffreestanding -nostdinc -Icompat-m68k -isystem compat -isystem $(SDK)/libc/include \
	-isystem $(shell m68k-linux-gnu-gcc -print-file-name=include) -I$(SDK) \
	-fno-pic -fno-pie -ffixed-a5 -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables \
	-ffunction-sections -fdata-sections -fno-strict-aliasing --param=min-pagesize=0 -D__A68_M68K__
PLAT := engine/plat_a68.c engine/libc_extra.c
SHADOW_A68 := -Iengine/shadow-a68
BRDEFS := -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_RDRAND=0 \
	-DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_POWER8=0 -DBR_LOMUL=1 -DBR_64=0
endif

CFLAGS := -std=c99 $(OPT) $(TFLAGS) -w $(DEFS)

# the trust list: Mozilla's, or (TEST_CA, tests only) with a test authority added, as another object so the two never mix
TA_O := $(if $(TEST_CA),$(B)/ta-test.o,$(B)/ta.o)
TS := $(if $(TEST_CA),-test)
O_LIB := $(patsubst %.c,$(B)/ns/%.o,$(NS_LIB_SRC))
O_NS := $(patsubst %.c,$(B)/ns/%.o,$(NS_SRC))
O_Z := $(patsubst %.c,$(B)/zlib/%.o,$(ZLIB_SRC))
O_BR := $(patsubst %.c,$(B)/bearssl/%.o,$(BEARSSL_SRC))
O_PNG := $(patsubst %.c,$(B)/png/%.o,$(PNG_SRC))
O_JPEG := $(patsubst %.c,$(B)/jpeg/%.o,$(JPEG_SRC))
O_ENG := $(patsubst %.c,$(B)/engine/%.o,$(ENGINE_SRC)) $(B)/gen/res.o $(TA_O)
O_PLAT := $(patsubst %.c,$(B)/plat/%.o,$(PLAT))
OBJS := $(O_LIB) $(O_NS) $(O_Z) $(O_BR) $(O_PNG) $(O_JPEG) $(O_ENG)

.PHONY: all clean gen
all: $(T)

host: $(B)/nsbhost $(GEN)/fonts.bin
arm: $(B)/engine$(TS).bin $(GEN)/fonts.bin
m68k: $(B)/engine68k$(TS).o $(GEN)/fonts.bin

# --- generated files -------------------------------------------------------------------------------------------

HUBBUB_BIND := $(GEN)/inc/dom/bindings/hubbub/parser.h $(GEN)/inc/dom/bindings/hubbub/errors.h
$(GEN)/inc/dom/bindings/hubbub/%.h: $(NSALL)/libdom/bindings/hubbub/%.h
	@mkdir -p $(dir $@)
	cp $< $@

$(GEN)/Messages: $(NSALL)/netsurf/resources/FatMessages
	@mkdir -p $(GEN)
	gcc -I$(NSALL)/netsurf -o $(GEN)/split-messages $(NSALL)/netsurf/tools/split-messages.c -lz
	$(GEN)/split-messages -l en -p fb -f messages -o $@ $<

RES := Messages=$(GEN)/Messages default.css=$(NSALL)/netsurf/resources/default.css \
	quirks.css=$(NSALL)/netsurf/resources/quirks.css adblock.css=$(NSALL)/netsurf/resources/adblock.css \
	internal.css=$(NSALL)/netsurf/resources/internal.css user.css= welcome.html=res/welcome.html
$(GEN)/res.c: tools/mkres.py $(GEN)/Messages res/welcome.html
	$(PYTHON) tools/mkres.py -o $@ $(RES)

$(GEN)/brssl:
	@mkdir -p $(GEN)/brssl-build
	$(MAKE) -C $(BEARSSL) BUILD=$(abspath $(GEN))/brssl-build $(abspath $(GEN))/brssl-build/brssl
	cp $(GEN)/brssl-build/brssl $@

$(GEN)/tls_ta.c: tools/mkta.py $(NSALL)/netsurf/resources/ca-bundle | $(BRSSL)
	$(BRSSL) ta $(NSALL)/netsurf/resources/ca-bundle > $(GEN)/ta_raw.c
	$(PYTHON) tools/mkta.py -o $@ $(GEN)/ta_raw.c

# TEST_CA=ca.pem (host tests only): Mozilla's list plus a test authority, for test/server.py's HTTPS
ifneq ($(TEST_CA),)
TLS_TA := $(B)/tls_ta_test.c
$(TLS_TA): tools/mkta.py $(NSALL)/netsurf/resources/ca-bundle $(TEST_CA) | $(BRSSL)
	@mkdir -p $(B)
	cat $(NSALL)/netsurf/resources/ca-bundle $(TEST_CA) > $(B)/ca-test.pem
	$(BRSSL) ta $(B)/ca-test.pem > $(B)/ta_raw_test.c
	$(PYTHON) tools/mkta.py -o $@ $(B)/ta_raw_test.c
else
TLS_TA := $(GEN)/tls_ta.c
endif
$(TA_O): $(TLS_TA)
	@echo "  CC $<"
	@$(CC) $(CFLAGS) -I$(BEARSSL)/inc -c $< -o $@

$(GEN)/fonts.bin: tools/mkfonts.py
	@mkdir -p $(GEN)
	$(PYTHON) tools/mkfonts.py -o $@

gen: $(HUBBUB_BIND) $(GEN)/res.c $(GEN)/tls_ta.c

# --- compiling ---------------------------------------------------------------------------------------------------

$(B)/ns/lib%.o: $(NSALL)/lib%.c | $(HUBBUB_BIND)
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -I$(NSALL)/$(firstword $(subst /, ,lib$*))/src \
		-I$(NSALL)/$(firstword $(subst /, ,lib$*))/include $(LIBINC) -DNDEBUG -c $< -o $@ || \
		(echo "FAILED: $<"; false)

$(B)/ns/netsurf/%.o: $(NSALL)/netsurf/%.c | $(HUBBUB_BIND) $(GEN)/inc/pnglibconf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) $(NSDEFS) $(NSINC) $(LIBINC) -c $< -o $@ || (echo "FAILED: $<"; false)

$(B)/zlib/%.o: $(ZLIB)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -DZ_SOLO -DNO_GZIP_FILES -I$(ZLIB) -c $< -o $@ || (echo "FAILED: $<"; false)

# libpng's own configuration without writing and stdio: the engine only reads PNGs
$(GEN)/inc/pnglibconf.h: $(PNG)/scripts/pnglibconf.h.prebuilt
	@mkdir -p $(dir $@)
	sed -e '/define PNG_.*WRITE/d' -e '/define PNG_STDIO_SUPPORTED/d' \
	    -e '/define PNG_CONSOLE_IO_SUPPORTED/d' -e '/define PNG_SAVE_INT_32_SUPPORTED/d' $< > $@

$(B)/png/%.o: $(PNG)/%.c $(GEN)/inc/pnglibconf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) $(PNGDEFS) -I$(GEN)/inc -I$(ZLIB) -c $< -o $@ || (echo "FAILED: $<"; false)

$(B)/jpeg/%.o: $(JPEG)/%.c engine/jpeg/jconfig.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -Iengine/jpeg -I$(JPEG) -c $< -o $@ || (echo "FAILED: $<"; false)

$(B)/bearssl/%.o: $(BEARSSL)/src/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) $(BRDEFS) -I$(BEARSSL)/inc -I$(BEARSSL)/src -c $< -o $@ || (echo "FAILED: $<"; false)

$(B)/engine/%.o: engine/%.c engine/nsb.h engine/nsbeng.h | $(HUBBUB_BIND)
	@mkdir -p $(dir $@)
	@echo "  CC $<"
	@$(CC) $(CFLAGS) -Wall -Wno-unused-parameter $(NSDEFS) $(NSINC) $(LIBINC) -c $< -o $@

$(B)/gen/%.o: $(GEN)/%.c
	@mkdir -p $(dir $@)
	@echo "  CC $<"
	@$(CC) $(CFLAGS) -I$(BEARSSL)/inc -c $< -o $@

$(B)/plat/%.o: %.c engine/nsb.h engine/nsbeng.h
	@mkdir -p $(dir $@)
	@echo "  CC $<"
	@$(CC) $(CFLAGS) -Wall -Wno-unused-parameter $(NSDEFS) $(NSINC) $(LIBINC) -c $< -o $@

# --- linking -----------------------------------------------------------------------------------------------------

$(B)/nsbhost: $(OBJS) $(O_PLAT)
	@echo "  LINK $@"
	@$(CC) $(LDFLAGS) -o $@ $^ -lm

# the SDK's runtime and C library, compiled as library code (no builtins turned back into calls to themselves)
SDKRT := $(B)/sdk/a68libc.o $(B)/sdk/a68math.o
ifeq ($(T),arm)
SDKRT += $(B)/sdk/a68arm_rt.o $(B)/sdk/a68setjmp.o
else
SDKRT += $(B)/sdk/m68k_rt.o $(B)/sdk/m68k_setjmp.o
endif
$(B)/sdk/m68k_setjmp.o: engine/m68k_setjmp.S
	@mkdir -p $(dir $@)
	@$(CC) -m68020 -c $< -o $@
$(B)/sdk/m68k_rt.o: engine/m68k_rt.c
	@mkdir -p $(dir $@)
	@echo "  CC $<"
	@$(CC) $(CFLAGS) -fno-builtin -fno-tree-loop-distribute-patterns -c $< -o $@
$(B)/sdk/a68arm_rt.o: $(SDK)/a68arm_rt.c
	@mkdir -p $(dir $@)
	@echo "  CC $<"
	@$(CC) $(CFLAGS) -fno-builtin -fno-tree-loop-distribute-patterns -c $< -o $@
$(B)/sdk/%.o: $(SDK)/libc/%.c
	@mkdir -p $(dir $@)
	@echo "  CC $<"
	@$(CC) $(CFLAGS) -fno-builtin -fno-tree-loop-distribute-patterns -c $< -o $@
$(B)/sdk/%.o: $(SDK)/libc/%.S
	@mkdir -p $(dir $@)
	@echo "  AS $<"
	@$(CC) $(TFLAGS) -c $< -o $@

ARMLD := aarch64-linux-gnu-ld
LIBGCC_ARM := $(shell aarch64-linux-gnu-gcc -mbig-endian -print-libgcc-file-name)
$(B)/engine$(TS).elf: $(OBJS) $(O_PLAT) $(SDKRT)
	@echo "  LINK $@"
	@$(ARMLD) -EB -T $(SDK)/a68arm.ld --emit-relocs --no-warn-rwx-segments --gc-sections -e a68_main \
		-Map $(B)/engine$(TS).map -o $@ $(O_PLAT) $(OBJS) $(SDKRT) $(LIBGCC_ARM)
$(B)/engine$(TS).bin: $(B)/engine$(TS).elf
	$(PYTHON) $(SDK)/mkblob.py $< -o $@ --private
	@ls -l $@

# the 68k engine: one object for the Mac program (mac/), linked from everything nsb_engine_68k reaches; only that name
# stays global, so the SDK library's memcpy, malloc... do not meet the program's own
M68LD := m68k-linux-gnu-ld
$(B)/engine68k$(TS).o: $(OBJS) $(O_PLAT) $(SDKRT)
	@echo "  LINK $@"
	@$(M68LD) -r --gc-sections -u nsb_engine_68k -Map $(B)/engine68k$(TS).map -o $(B)/engine68k$(TS)-all.o $(O_PLAT) $(OBJS) $(SDKRT)
	@m68k-linux-gnu-objcopy --keep-global-symbol=nsb_engine_68k $(B)/engine68k$(TS)-all.o $@
	@m68k-linux-gnu-size $@

clean:
	find build -name '*.o' -delete 2>/dev/null || true

objs: $(OBJS) $(O_PLAT)

# ---- the Mac program, Aurora68 Browser (mac/): its own front end in C (mac/c's kit), the 68k engine linked in and the
# ARM engine and the fonts as resources. "make app" builds build/mac/Aurora68-Browser.bin (MacBinary) from the release
# engines only: a TEST_CA build never reaches it.
MB := build/mac
MAS := m68k-linux-gnu-as -m68020
MCFLAGS := -m68020 -O2 -std=gnu99 -ffreestanding -fno-builtin -fno-pic -fno-pie -ffixed-a5 -fno-strict-aliasing \
	-Wall -Wextra -Wno-unused-parameter --param=min-pagesize=0 -I../c -I$(MB) -Icompat-m68k -I$(SDK) -Iengine
MLIBGCC := $(shell m68k-linux-gnu-gcc -m68020 -print-libgcc-file-name)
MTOOLS := ../../tools/mac
MHDRS := ../c/toolbox.h ../c/screens.h $(MB)/toolbox_gen.h engine/nsb.h mac/net.h mac/macroman.h $(SDK)/a68native.h $(SDK)/a68ask.h
$(MB)/traps.txt: ../c/traps.txt mac/traps.txt
	@mkdir -p $(MB)
	cat $^ > $@
$(MB)/toolbox_glue.s $(MB)/toolbox_gen.h: $(MB)/traps.txt $(MTOOLS)/mktraps.py
	$(PYTHON) $(MTOOLS)/mktraps.py $< -s $(MB)/toolbox_glue.s -H $(MB)/toolbox_gen.h
$(MB)/%.o: $(MB)/%.s
	$(MAS) -o $@ $<
$(MB)/%.o: mac/%.s
	@mkdir -p $(MB)
	$(MAS) -o $@ $<
$(MB)/libc.o: ../c/libc.c $(MHDRS)
	m68k-linux-gnu-gcc $(MCFLAGS) -c -o $@ $<
$(MB)/%.o: mac/%.c $(MHDRS)
	m68k-linux-gnu-gcc $(MCFLAGS) -c -o $@ $<
M_OBJS := $(MB)/crt0.o $(MB)/toolbox_glue.o $(MB)/libc.o $(MB)/glue.o $(MB)/net.o $(MB)/browser.o
$(MB)/browser.elf: $(M_OBJS) build/m68k/engine68k.o ../c/app.ld
	m68k-linux-gnu-ld -T ../c/app.ld --emit-relocs --no-warn-rwx-segments -z noexecstack -Map $(MB)/browser.map \
		-o $@ $(M_OBJS) build/m68k/engine68k.o $(MLIBGCC)
	m68k-linux-gnu-size $@
# the engines are built by their own makes (T=arm, T=m68k), always without the test CA; only the outer make
# (T=host) has these rules, or they would replace the inner makes' own
ifeq ($(T),host)
build/m68k/engine68k.o: FORCE
	$(MAKE) T=m68k TEST_CA= m68k
build/arm/engine.bin: FORCE
	$(MAKE) T=arm TEST_CA= arm
FORCE:
.PHONY: FORCE
endif
# the memory the Finder gives it: the program (about 2.5 MB with the 68k engine), the fonts and the ARM image as
# resources (3.7 MB), the page's picture and the engine's heap (12 MB or more for real pages)
$(MB)/Aurora68-Browser.bin: $(MB)/browser.elf build/arm/engine.bin $(GEN)/fonts.bin $(MTOOLS)/elf2app.py
	$(PYTHON) $(MTOOLS)/elf2app.py $< --name "Aurora68 Browser" --creator A68W --size 24576 --icons accel \
		--rsrc A68I:128:build/arm/engine.bin --rsrc NSBF:128:$(GEN)/fonts.bin -o $@
	@ls -l $@
app: $(MB)/Aurora68-Browser.bin
.PHONY: app
