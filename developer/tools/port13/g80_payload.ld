ENTRY(nova_entry)
/* port13 G80 payload: a:\NOVAG80.BIN, linked at 0x822000 (the first free address above the G80 program data, which
 * runs to 0x8215f6), read and entered (0x822009) by the stage 1 a:\GX80LDR.BIN (src/g80_stage1.S) that loader v6 loads
 * to 0x800000. Same layout rules as nova.ld (.data runs outside the file image). */
SECTIONS { . = 0x822000;
  .hdr  : { LONG(0x444c5847) LONG(__data_load + (__data_end - __data_start) - 0x822000) }
  .text : { *(.text.entry) . = ALIGN(0x800); *(.text*) *(.rodata*) }
  .loadmark : { KEEP(*(.loadmark)) }
  . = ALIGN(4); __data_load = .;
  .data ALIGN(__data_load + SIZEOF(.data), 64) : AT(__data_load) { __data_start = .; *(.data*) . = ALIGN(4); KEEP(*(.nver)) __data_end = .; }
  ASSERT(__data_end - nova_ver_trailer == 16, "G80: the version trailer (fw.c nova_ver_trailer) must be the last 16 bytes of the file")
  ASSERT(__data_end - __data_start <= 0x2000, ".data grew past its 8 KiB slot: raise the gap in the linker scripts")
  . = ALIGN(4); __bss_start = .; .bss : { *(.bss*) *(COMMON) } . = ALIGN(4); __bss_end = .; _end = .;
  /* NJ_LIMIT = the journal start (src/unhook.h NJ_AT): 0x918000; the emulator-only test flavour links with
   * --defsym=NJ_LIMIT=0x919000 and moves its journal there (mkg80.py G80_LAYOUT: its test entry points do not fit below 0x918000) */
  ASSERT(_end <= (DEFINED(NJ_LIMIT) ? NJ_LIMIT : 0x918000), "G80: NOVA overlaps its unhook journal (src/unhook.h NJ_AT; breadcrumbs 0x91f000)")
  ASSERT(__data_load + (__data_end - __data_start) - 0x822000 <= 0xfd000, "G80: payload file > stage 1 read limit 0xfd000")
  .g80scratch 0x91d700 (NOLOAD) : { __g80scratch_start = .; *(.g80scratch) . = ALIGN(4); __g80scratch_end = .; }
  ASSERT(__g80scratch_end <= 0x91f000, "G80: .g80scratch overlaps the breadcrumbs at 0x91f000")
  /* 21 Dec 2026: the breadcrumb page 0x91f000.. holds 16 words (fw.c BC); the rest takes NOLOAD objects that need no zeroing
   * (ui.c hits). KP_PROBE builds put their log at 0x91f100 and keep these objects in BSS instead */
  .g80bc 0x91f080 (NOLOAD) : { __g80bc_start = .; *(.g80bc) . = ALIGN(4); __g80bc_end = .; }
  ASSERT(__g80bc_end <= 0x91f800, "G80: .g80bc overlaps .g80keep at 0x91f800")
  /* card keeper (21 Dec 2026): the Live LUT's own table (feat.c kk_live), in the free page above the breadcrumbs, below
   * postboot1 at 0x920000 (stage 1 only reads 0x822000..0x920000) */
  .g80keep 0x91f800 (NOLOAD) : { __g80keep_start = .; *(.g80keep) . = ALIGN(4); __g80keep_end = .; }
  ASSERT(__g80keep_end <= 0x920000, "G80: .g80keep overlaps postboot1 at 0x920000")
  /* 22 Dec 2026: the top 64 KiB of the postboot1 0xFF tail (src/i18n.c: the language arena ends below it, 142 KiB, the largest
   * block ru 95 KB): live-view sprites that need no zeroing (ovl.c spr_chip, cleared in setup). Camera never writes there:
   * KP probe (fw.c KP_PB1T0..1), normal use */
  .g80hi 0xd10000 (NOLOAD) : { __g80hi_start = .; *(.g80hi) . = ALIGN(4); __g80hi_end = .; }
  ASSERT(__g80hi_end <= 0xd1fff8, "G80: .g80hi past the postboot1 window (postboot2 at 0xd20000)")
  .far __g80keep_end (NOLOAD) : { __far_start = .; *(.far) . = ALIGN(4); __far_end = .; }
  ASSERT(__far_end == __far_start, "G80: no FAR region (GX80's 0x7dd300.. is G80 program data)")
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) *(.note*) } }
