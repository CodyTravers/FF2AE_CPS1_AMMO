OUTPUT_FORMAT("elf32-m68k")
OUTPUT_ARCH(m68k)
ENTRY(_start)
MEMORY
{
  rom (rx) : ORIGIN = 0x000000, LENGTH = 0x180000   /* megaman's 1.5 MB; pack_cps1.py refuses a program too big for the set */
  ram (rw) : ORIGIN = 0xFF0000, LENGTH = 0x00E000
}
SECTIONS
{
  .text : { KEEP(*(.vectors)) *(.text .text.*) *(.rodata .rodata.*) . = ALIGN(4); } > rom
  .data : { __data_start = .; *(.data .data.*) . = ALIGN(4); __data_end = .; } > ram AT > rom
  __data_load = LOADADDR(.data);
  .bss (NOLOAD) : { __bss_start = .; *(.bss .bss.* COMMON) . = ALIGN(4); __bss_end = .; } > ram
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
