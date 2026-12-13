#!/usr/bin/env python3
"""mkfonts.py - Aurora68 Browser's fonts: Liberation Sans, Serif and Mono drawn at the sizes pages use, smoothed
(16 levels), packed for engine/font.c. GPL-2.0-only (the program); the glyphs are Liberation's (SIL Open Font Licence 1.1,
mac/browser/README.md).

    mkfonts.py --dir /usr/share/fonts/truetype/liberation -o fonts.bin

The pack, big-endian:
    'NSBF', u32 faces, then per face: u8 family (0 sans, 1 serif, 2 mono), u8 style (1 bold, 2 italic), u16 pixel size,
    u32 offset of its data.
    A face's data: u16 ascent, u16 descent, u16 glyphs, u16 0, then glyphs x u16 code point (sorted), then glyphs x
    { s8 left, s8 top (above the baseline), u8 width, u8 height, u8 advance, u8 0, u16 0, u32 offset of the
    picture (rows of (width + 1) / 2 bytes, high nibble first) from the face's data }.
"""
import argparse, os, struct
from PIL import Image, ImageFont

ap = argparse.ArgumentParser()
ap.add_argument('--dir', default='/usr/share/fonts/truetype/liberation')
ap.add_argument('--sizes', default='9,10,11,12,13,14,16,18,20,24,28,32')
ap.add_argument('-o', required=True)
a = ap.parse_args()

FACES = [
    (0, 0, 'LiberationSans-Regular.ttf'), (0, 1, 'LiberationSans-Bold.ttf'), (0, 2, 'LiberationSans-Italic.ttf'),
    (0, 3, 'LiberationSans-BoldItalic.ttf'),
    (1, 0, 'LiberationSerif-Regular.ttf'), (1, 1, 'LiberationSerif-Bold.ttf'), (1, 2, 'LiberationSerif-Italic.ttf'),
    (2, 0, 'LiberationMono-Regular.ttf'), (2, 1, 'LiberationMono-Bold.ttf'),
]
CPS = list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) + [
    0x0131, 0x0152, 0x0153, 0x0160, 0x0161, 0x0178, 0x017D, 0x017E, 0x0192, 0x02C6, 0x02DC,
    0x2010, 0x2011, 0x2012, 0x2013, 0x2014, 0x2015, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2020, 0x2021,
    0x2022, 0x2026, 0x2030, 0x2032, 0x2033, 0x2039, 0x203A, 0x2044, 0x20AC, 0x2122, 0x2190, 0x2191, 0x2192, 0x2193,
    0x2212, 0x2260, 0x2264, 0x2265, 0x25B2, 0x25B6, 0x25BC, 0x25C0, 0x25CF, 0x2713, 0x2715, 0xFFFD]
sizes = [int(s) for s in a.sizes.split(',')]

def face_data(path, size):
    f = ImageFont.truetype(path, size)
    asc, desc = f.getmetrics()
    cps, heads, pics = [], [], bytearray()
    for cp in sorted(CPS):
        ch = chr(cp)
        try:
            mask, (ox, oy) = f.getmask2(ch, mode='L')
        except Exception:
            continue
        adv = int(round(f.getlength(ch)))
        w, h = mask.size
        im = Image.frombytes('L', (w, h), bytes(mask)) if w and h else None
        # crop to the ink
        if im is not None:
            bb = im.getbbox()
            if bb is None:
                w = h = 0
            else:
                im = im.crop(bb)
                ox += bb[0]; oy += bb[1]
                w, h = im.size
        left, top = ox, asc - oy
        if not (-128 <= left < 128 and -128 <= top < 128 and w < 256 and h < 256 and adv < 256):
            continue
        off = len(pics)
        if w and h:
            px = im.tobytes()
            for y in range(h):
                row = px[y * w:(y + 1) * w]
                for x in range(0, w, 2):
                    hi = row[x] >> 4
                    lo = row[x + 1] >> 4 if x + 1 < w else 0
                    pics.append(hi << 4 | lo)
        cps.append(cp)
        heads.append((left, top, w, h, adv, off))
    n = len(cps)
    hdr = struct.pack('>HHHH', asc, desc, n, 0)
    hdr += b''.join(struct.pack('>H', c) for c in cps)
    if len(hdr) % 4:
        hdr += b'\0' * (4 - len(hdr) % 4)
    base = len(hdr) + n * 12
    hdr += b''.join(struct.pack('>bbBBBBHI', l, t, w, h, adv, 0, 0, base + off) for (l, t, w, h, adv, off) in heads)
    out = hdr + bytes(pics)
    if len(out) % 4:
        out += b'\0' * (4 - len(out) % 4)
    return out

entries, blobs = [], []
for fam, style, name in FACES:
    for s in sizes:
        entries.append((fam, style, s))
        blobs.append(face_data(os.path.join(a.dir, name), s))
off = 8 + 8 * len(entries)
table = b''
for (fam, style, s), b in zip(entries, blobs):
    table += struct.pack('>BBHI', fam, style, s, off)
    off += len(b)
data = b'NSBF' + struct.pack('>I', len(entries)) + table + b''.join(blobs)
open(a.o, 'wb').write(data)
print(f'{a.o}: {len(entries)} faces, {len(data)} bytes')
