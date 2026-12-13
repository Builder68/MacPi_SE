#!/usr/bin/env python3
"""mkta.py - the certificate authorities Aurora68 Browser trusts, as C: wraps what BearSSL's `brssl ta CA-BUNDLE`
prints (a static TAs[] table) as engine/tls_ta.c's nsb_tas[], nsb_tas_n and nsb_build_time, the time no
certificate check goes below (a Mac whose clock was never set says 1904). GPL-2.0-only.

    brssl ta ca-bundle > ta_raw.c
    mkta.py -o tls_ta.c [--time UNIX] ta_raw.c
"""
import argparse
import re
import time

ap = argparse.ArgumentParser()
ap.add_argument('-o', required=True)
ap.add_argument('--time', type=int, default=0)
ap.add_argument('raw')
a = ap.parse_args()
src = open(a.raw).read()
n = re.search(r'#define TAs_NUM\s+(\d+)', src)
if not n or 'static const br_x509_trust_anchor TAs[' not in src:
    raise SystemExit('mkta.py: not brssl ta output')
src = src.replace('static const br_x509_trust_anchor TAs[', 'const br_x509_trust_anchor nsb_tas[')
src = re.sub(r'#define TAs_NUM\s+\d+\n', '', src)
t = a.time or int(time.time())
out = ['/* made by mac/browser/tools/mkta.py from NetSurf\'s resources/ca-bundle (Mozilla\'s list): do not edit */',
       '#include <stdint.h>', '#include <stddef.h>', '#include "bearssl.h"', '', src.strip(), '',
       'const size_t nsb_tas_n = %s;' % n.group(1),
       'const uint32_t nsb_build_time = %du;' % t, '']
open(a.o, 'w').write('\n'.join(out))
