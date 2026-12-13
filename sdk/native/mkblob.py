#!/usr/bin/env python3
# mkblob.py - an ARM image for Aurora68's native calls from a big-endian AArch64 ELF (sdk/native/README.md). MPL-2.0.
#
#   mkblob.py prog.elf -o prog.armc [--c NAME prog_armc.h]
#
# The ELF is linked with a68arm.ld (everything at 0) and --emit-relocs. The image is a 32-byte header (all
# big-endian; psmac_native.h struct a68n_image), the bytes from 0 to the end of the data, then one 32-bit offset
# for each 64-bit absolute word the kernel must move by the load address (R_AARCH64_ABS64). The other
# relocations a -fno-pic -mcmodel=small build makes are relative to the code's own place, or only take the low
# 12 bits of an address, which a 4 KiB-aligned load leaves alone; anything else is refused with its name.
# With --c the image is also written as a C array, for a Mac program that carries it inside itself.
import argparse
import struct
import sys
import zlib

R_ABS64 = 257
RELATIVE_OK = {
    0: "NONE", 260: "PREL64", 261: "PREL32", 262: "PREL16", 273: "LD_PREL_LO19", 274: "ADR_PREL_LO21",
    275: "ADR_PREL_PG_HI21", 276: "ADR_PREL_PG_HI21_NC", 277: "ADD_ABS_LO12_NC", 278: "LDST8_ABS_LO12_NC",
    279: "TSTBR14", 280: "CONDBR19", 282: "JUMP26", 283: "CALL26", 284: "LDST16_ABS_LO12_NC",
    285: "LDST32_ABS_LO12_NC", 286: "LDST64_ABS_LO12_NC", 287: "MOVW_PREL_G0", 288: "MOVW_PREL_G0_NC",
    289: "MOVW_PREL_G1", 290: "MOVW_PREL_G1_NC", 291: "MOVW_PREL_G2", 292: "MOVW_PREL_G2_NC", 293: "MOVW_PREL_G3",
    299: "LDST128_ABS_LO12_NC",
}
REFUSED = {258: "ABS32", 259: "ABS16", 263: "MOVW_UABS_G0", 264: "MOVW_UABS_G0_NC", 265: "MOVW_UABS_G1",
           266: "MOVW_UABS_G1_NC", 267: "MOVW_UABS_G2", 268: "MOVW_UABS_G2_NC", 269: "MOVW_UABS_G3",
           311: "ADR_GOT_PAGE", 312: "LD64_GOT_LO12_NC", 1027: "RELATIVE"}

SHT_SYMTAB, SHT_RELA, SHT_NOBITS, SHT_PROGBITS = 2, 4, 8, 1
SHF_ALLOC = 2
MAGIC = 0x41363841   # 'A68A'


def fail(msg):
    sys.stderr.write("mkblob.py: " + msg + "\n")
    sys.exit(1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf")
    ap.add_argument("-o", required=True)
    ap.add_argument("--c", nargs=2, metavar=("NAME", "FILE"))
    ap.add_argument("--entry", default="a68_main")
    ap.add_argument("--private", action="store_true",
                    help="a copy of its own at every load (zeroed BSS), never shared with an earlier one")
    a = ap.parse_args()
    d = open(a.elf, "rb").read()
    if d[:4] != b"\x7fELF" or d[4] != 2 or d[5] != 2:
        fail("%s: not a 64-bit big-endian ELF (compile with -mbig-endian, link with -EB)" % a.elf)
    (e_type, e_machine) = struct.unpack_from(">HH", d, 16)
    if e_machine != 183:
        fail("%s: not AArch64" % a.elf)
    e_shoff, = struct.unpack_from(">Q", d, 40)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(">HHH", d, 58)
    secs = []
    for i in range(e_shnum):
        nm, ty, fl, addr, off, size, link, info, align, ent = struct.unpack_from(">IIQQQQIIQQ", d, e_shoff + i * e_shentsize)
        secs.append(dict(nm=nm, ty=ty, fl=fl, addr=addr, off=off, size=size, link=link, info=info, ent=ent))
    shstr = secs[e_shstrndx]

    def name(s):
        o = shstr["off"] + s["nm"]
        return d[o:d.index(b"\0", o)].decode()

    for s in secs:
        s["name"] = name(s)

    # the image: every allocated section with contents, at its address
    prog = [s for s in secs if s["fl"] & SHF_ALLOC and s["ty"] != SHT_NOBITS and s["size"]]
    bss = [s for s in secs if s["fl"] & SHF_ALLOC and s["ty"] == SHT_NOBITS and s["size"]]
    for s in prog + bss:
        if s["name"] in (".init_array", ".fini_array", ".ctors", ".dtors"):
            fail("%s: constructors are not run in an ARM image" % s["name"])
    size = max((s["addr"] + s["size"] for s in prog), default=0)
    img = bytearray(size)
    for s in prog:
        img[s["addr"]:s["addr"] + s["size"]] = d[s["off"]:s["off"] + s["size"]]
    end = max((s["addr"] + s["size"] for s in bss), default=size)
    if bss and min(s["addr"] for s in bss) < size:
        fail("the BSS must come after the code and data (link with a68arm.ld)")
    bss_size = end - size

    # the entry point
    entry = None
    for s in secs:
        if s["ty"] != SHT_SYMTAB:
            continue
        strtab = secs[s["link"]]
        for k in range(s["size"] // 24):
            st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from(">IBBHQQ", d, s["off"] + 24 * k)
            o = strtab["off"] + st_name
            if d[o:d.index(b"\0", o)].decode() == a.entry:
                entry = st_value
    if entry is None:
        fail("no %s in %s (A68_MAIN in a68arm.h defines it)" % (a.entry, a.elf))

    # the relocations --emit-relocs kept; in a linked file r_offset is the address
    relocs = set()
    for s in secs:
        if s["ty"] != SHT_RELA:
            continue
        target = secs[s["info"]]
        if not target["fl"] & SHF_ALLOC:
            continue
        for k in range(s["size"] // 24):
            r_offset, r_info, r_addend = struct.unpack_from(">QQq", d, s["off"] + 24 * k)
            ty = r_info & 0xffffffff
            at = r_offset if e_type == 2 else target["addr"] + r_offset
            if ty == R_ABS64:
                if at % 8 or at + 8 > size:
                    fail("a 64-bit address at %#x the kernel cannot move (unaligned, or in the BSS)" % at)
                relocs.add(at)
            elif ty not in RELATIVE_OK:
                fail("relocation R_AARCH64_%s at %#x in %s: compile with -fno-pic -fno-pie -mcmodel=small"
                     % (REFUSED.get(ty, str(ty)), at, target["name"]))
    relocs = sorted(relocs)

    crc = zlib.crc32(bytes(img)) & 0xffffffff
    hdr = struct.pack(">IHHIIIIII", MAGIC, 1, 32, entry, size, bss_size, len(relocs), 1 if a.private else 0, crc)
    out = hdr + bytes(img) + b"".join(struct.pack(">I", r) for r in relocs)
    open(a.o, "wb").write(out)
    if a.c:
        nm, path = a.c
        with open(path, "w") as f:
            f.write("/* made by sdk/native/mkblob.py from %s: %d bytes */\n" % (a.elf.split("/")[-1], len(out)))
            f.write("static const unsigned char %s[%d] = {\n" % (nm, len(out)))
            for i in range(0, len(out), 16):
                f.write("\t" + ", ".join("0x%02x" % b for b in out[i:i + 16]) + ",\n")
            f.write("};\n")
    print("%s: %d bytes of code and data, %d of BSS, %d relocations, entry %#x" % (a.o, size, bss_size, len(relocs), entry))


if __name__ == "__main__":
    main()
