#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# mac/browser/tools/fetch-deps.sh - download the sources Aurora68 Browser's engine is built from into deps/ (not kept
# in the repository): NetSurf 3.11 with its libraries, BearSSL 0.6, zlib 1.3.1, libpng 1.6.43 and the IJG's jpeg 9f.
# Each archive is checked against the SHA-256 it was built and tested with; one that differs is refused. Run from
# mac/browser:
#
#     tools/fetch-deps.sh            # then: make T=arm, make T=m68k, make app
#
# DEPS=dir puts them elsewhere (the Makefile's DEPS= must then say the same).
set -euo pipefail
cd "$(dirname "$0")/.."
DEPS=${DEPS:-deps}
mkdir -p "$DEPS/archives"

fetch() {   # url sha256 directory-it-unpacks-to
	local url=$1 sum=$2 dir=$3 file
	file="$DEPS/archives/$(basename "$url")"
	if [ -d "$DEPS/$dir" ]; then echo "have $dir"; return; fi
	if [ ! -f "$file" ]; then
		curl -fL --retry 3 -o "$file.part" "$url"
		mv "$file.part" "$file"
	fi
	if ! echo "$sum  $file" | sha256sum -c --quiet -; then
		echo "$file: not the expected archive (SHA-256 differs); left in place, not unpacked" >&2
		exit 1
	fi
	tar -xzf "$file" -C "$DEPS"
	echo "unpacked $dir"
}

fetch https://download.netsurf-browser.org/netsurf/releases/source-full/netsurf-all-3.11.tar.gz \
	4dea880ff3c2f698bfd62c982b259340f9abcd7f67e6c8eb2b32c61f71644b7b netsurf-all-3.11
fetch https://bearssl.org/bearssl-0.6.tar.gz \
	6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14 bearssl-0.6
fetch https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz \
	9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 zlib-1.3.1
fetch https://download.sourceforge.net/libpng/libpng-1.6.43.tar.gz \
	e804e465d4b109b5ad285a8fb71f0dd3f74f0068f91ce3cdfde618180c174925 libpng-1.6.43
fetch https://www.ijg.org/files/jpegsrc.v9f.tar.gz \
	04705c110cb2469caa79fb71fba3d7bf834914706e9641a4589485c1f832565b jpeg-9f

echo "deps ready in $DEPS"
