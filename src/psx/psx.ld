/* The PS1 program's linker script (docs/PS1.md, "Memory").
 *
 * It follows PSn00bSDK's exe.ld, with two changes:
 * - The program starts at 0x800FB000, above the game's sections, which keep their N64 addresses: main's data and BSS
 *   at 0x8002BE30 to 0x8007FCE0, the overlays' at 0x800C5AD0 to 0x800FAFA0. game_vars.ld, which the build writes from
 *   the decompilation's map (tools/psx/game_vars_psx.py), names every game variable there.
 * - The program must end below the stack (main.c checks it as well).
 * - The code of the two overlays (docs/PS1.md, "Memory") shares one range, as on the N64: overlay 1 is the folder
 *   code_80090000, overlay 2 the folders ovl2_80090000, code_8009D7A0, code_800BBA00 and code_800DE9C0 (the
 *   decompilation's splat.yaml). Their code and read-only data are not in the program's image: make_disc.py writes
 *   them as OVL1.BIN and OVL2.BIN, and port_overlay_load reads the one the game asks for. NOCROSSREFS makes a call from
 *   one overlay into the other a link error; main may call into either, as on the N64. */
ENTRY(_start)

MEMORY {
	APP_RAM (rwx) : ORIGIN = 0x800FB000, LENGTH = 0x801F8000 - 0x800FB000
	/* where the overlays' code is kept in the ELF, apart from the program (no such memory on the PS1) */
	OVL_STORE (rx) : ORIGIN = 0x10000000, LENGTH = 0x200000
}

INCLUDE game_vars.ld

SECTIONS {
	.text : {
		__text_start = .;
		EXCLUDE_FILE(*code_80090000* *ovl2_80090000* *code_8009D7A0* *code_800BBA00* *code_800DE9C0*) *(.text .text.*)
		*(.gnu.linkonce.t.*)
		*(.plt .MIPS.stubs)
	} > APP_RAM
	.rodata : {
		EXCLUDE_FILE(*code_80090000* *ovl2_80090000* *code_8009D7A0* *code_800BBA00* *code_800DE9C0*) *(.rodata .rodata.*)
		*(.gnu.linkonce.r.*)
	} > APP_RAM

	. = ALIGN(16);
	OVERLAY : NOCROSSREFS AT(ORIGIN(OVL_STORE)) {
		.ovl1 { *code_80090000*(.text .text.* .rodata .rodata.*) . = ALIGN(16); }
		.ovl2 {
			*ovl2_80090000*(.text .text.* .rodata .rodata.*)
			*code_8009D7A0*(.text .text.* .rodata .rodata.*)
			*code_800BBA00*(.text .text.* .rodata .rodata.*)
			*code_800DE9C0*(.text .text.* .rodata .rodata.*)
			. = ALIGN(16);
		}
	} > APP_RAM
	td_ovl_code = ADDR(.ovl1);
	td_ovl_code_end = .;
	td_ovl1_code_size = SIZEOF(.ovl1);
	td_ovl2_code_size = SIZEOF(.ovl2);

	.ctors : ALIGN(16) {
		__CTOR_LIST__ = .;
		LONG(((__CTOR_END__ - __CTOR_LIST__) / 4) - 2)
		KEEP(*(SORT(.ctors.*)))
		KEEP(*(.ctors))
		LONG(0)
		__CTOR_END__ = .;
	} > APP_RAM AT> APP_RAM
	.dtors : ALIGN(16) {
		__DTOR_LIST__ = .;
		LONG(((__DTOR_END__ - __DTOR_LIST__) / 4) - 2)
		KEEP(*(SORT(.dtors.*)))
		KEEP(*(.dtors))
		LONG(0)
		__DTOR_END__ = .;
	} > APP_RAM AT> APP_RAM

	.data : {
		*(.data .data.* .gnu.linkonce.d.*)
	} > APP_RAM AT> APP_RAM

	HIDDEN(_gp = ALIGN(16) + 0x7ff0);
	.sdata : {
		*(.sdata .sdata.* .gnu.linkonce.s.*)
	} > APP_RAM AT> APP_RAM

	. = ALIGN((. != 0) ? 4 : 1);
	__bss_start = .;
	.sbss (NOLOAD) : {
		*(.sbss .sbss.* .gnu.linkonce.sb.*)
		*(.scommon)
	} > APP_RAM
	.bss (NOLOAD) : {
		*(.bss .bss.* .gnu.linkonce.b.*)
		*(COMMON)
	} > APP_RAM
	. = ALIGN((. != 0) ? 4 : 1);
	_end = .;

	.dummy (NOLOAD) : {
		KEEP(*(.dummy))
	} > APP_RAM

	/DISCARD/ : {
		*(.note.* .gnu_debuglink .gnu.lto_*)
		*(.MIPS.abiflags)
	}
}

ASSERT(__text_start >= td_overlays_hi, "the program overlaps the overlays' sections")
