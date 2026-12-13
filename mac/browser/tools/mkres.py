#!/usr/bin/env python3
"""mkres.py - the files Aurora68 Browser's engine carries (style sheets, NetSurf's messages, its own pages) as a C
table, engine/res.c's nsb_resources[]. GPL-2.0-only.

    mkres.py -o res.c NAME=path [NAME=path ...]
"""
import argparse

ap = argparse.ArgumentParser()
ap.add_argument('-o', required=True)
ap.add_argument('files', nargs='+')
a = ap.parse_args()
o = ['/* made by mac/browser/tools/mkres.py: do not edit */', '#include <stdint.h>', '#include <stddef.h>', '',
     'struct nsb_res { const char *name; const uint8_t *data; uint32_t len; };', '']
names = []
for i, f in enumerate(a.files):
    name, path = f.split('=', 1)
    data = open(path, 'rb').read() if path else b''
    names.append((name, i, len(data)))
    o.append('static const uint8_t r%d[%d] = {' % (i, len(data) + 1))
    for k in range(0, len(data), 20):
        o.append('\t' + ', '.join('%d' % b for b in data[k:k + 20]) + ',')
    o.append('\t0\n};')
o.append('const struct nsb_res nsb_resources[] = {')
for name, i, n in names:
    o.append('\t{ "%s", r%d, %d },' % (name, i, n))
o.append('\t{ NULL, NULL, 0 }\n};')
open(a.o, 'w').write('\n'.join(o) + '\n')
