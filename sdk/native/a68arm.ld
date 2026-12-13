/* a68arm.ld - the link of an ARM image for Aurora68's native calls (sdk/native/README.md). MPL-2.0.
   Everything at 0, in the order the image is laid out: code, constants, data, then the zeroed BSS. The kernel
   loads the image at a 4 KiB boundary, so ADRP's page arithmetic holds; the 64-bit absolute words (pointers in
   data) are listed by mkblob.py from the relocations --emit-relocs keeps, and moved by the kernel. */
OUTPUT_FORMAT("elf64-bigaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(a68_main)

SECTIONS
{
    . = 0;
    .text : { *(.text.a68_main) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(16);
    .data : { *(.data .data.* .data.rel.ro .data.rel.ro.*) }
    . = ALIGN(16);
    .bss : { *(.bss .bss.* COMMON) }
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame_hdr) *(.interp) *(.dynamic) *(.dynsym) *(.dynstr) *(.hash) *(.gnu.hash) }
}
