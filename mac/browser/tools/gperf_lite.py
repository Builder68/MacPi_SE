#!/usr/bin/env python3
"""gperf_lite.py - the part of GNU gperf NetSurf's libraries use (libhubbub's element-type.gperf, libsvgtiny's
colors.gperf), for build machines without gperf. GPL-2.0-only (part of Aurora68 Browser).

    gperf_lite.py input.gperf -o output.c [--static]

Reads %define lookup-function-name, %ignore-case and %struct-type; copies the %{ %} block; writes the keywords
as `wordlist[]` sorted by key (lower case when %ignore-case) and a lookup(str, len) that does a binary search.
The struct's first member must be the key (const char *), as gperf requires.
"""
import argparse, re

ap = argparse.ArgumentParser()
ap.add_argument('input')
ap.add_argument('-o', required=True)
ap.add_argument('--static', action='store_true', help='make wordlist static (libhubbub sed\'s it so)')
a = ap.parse_args()

text = open(a.input).read()
head, _, rest = text.partition('\n%%\n')
body = rest.split('\n%%\n')[0]
lookup = 'in_word_set'
ignore = False
code = []
struct = None
in_code = False
for line in head.split('\n'):
    if line.startswith('%{'):
        in_code = True
        continue
    if line.startswith('%}'):
        in_code = False
        continue
    if in_code:
        code.append(line)
        continue
    m = re.match(r'%define\s+lookup-function-name\s+(\S+)', line)
    if m:
        lookup = m.group(1)
    if line.strip() == '%ignore-case':
        ignore = True
    m = re.match(r'struct\s+(\w+)\s*;', line)
    if m:
        struct = m.group(1)
if not struct:
    raise SystemExit('gperf_lite: no struct declaration')

words = []
for line in body.split('\n'):
    if not line.strip() or line.startswith('#'):
        continue
    key, _, val = line.partition(',')
    words.append((key.strip(), val.strip()))
fold = (lambda s: s.lower()) if ignore else (lambda s: s)
words.sort(key=lambda w: fold(w[0]).encode())

o = ['/* made by gperf_lite.py from %s: do not edit */' % a.input.split('/')[-1]]
o += code
o.append('%sconst struct %s wordlist[] = {' % ('static ' if a.static else '', struct))
for k, v in words:
    o.append('\t{ "%s", %s },' % (k, v))
o.append('};')
o.append('')
o.append('static int %s_cmp(const char *s, size_t len, const char *key)' % lookup)
o.append('{')
o.append('\tsize_t i;')
o.append('\tfor (i = 0; i < len && key[i]; i++) {')
if ignore:
    o.append('\t\tunsigned char c = (unsigned char)s[i], k = (unsigned char)key[i];')
    o.append("\t\tif (c >= 'A' && c <= 'Z') c += 32;")
    o.append("\t\tif (k >= 'A' && k <= 'Z') k += 32;")
else:
    o.append('\t\tunsigned char c = (unsigned char)s[i], k = (unsigned char)key[i];')
o.append('\t\tif (c != k) return c < k ? -1 : 1;')
o.append('\t}')
o.append('\tif (i < len) return 1;')
o.append('\treturn key[i] ? -1 : 0;')
o.append('}')
o.append('')
o.append('const struct %s *%s(const char *str, size_t len)' % (struct, lookup))
o.append('{')
o.append('\tsize_t lo = 0, hi = sizeof(wordlist) / sizeof(wordlist[0]);')
o.append('\twhile (lo < hi) {')
o.append('\t\tsize_t mid = (lo + hi) / 2;')
o.append('\t\tint c = %s_cmp(str, len, wordlist[mid].name);' % lookup)
o.append('\t\tif (c == 0) return &wordlist[mid];')
o.append('\t\tif (c < 0) hi = mid; else lo = mid + 1;')
o.append('\t}')
o.append('\treturn NULL;')
o.append('}')
open(a.o, 'w').write('\n'.join(o) + '\n')
