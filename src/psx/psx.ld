/* The PS1 program's linker script (docs/PS1.md, "Memory").
 *
 * It follows PSn00bSDK's exe.ld, with two changes:
 * - The program starts at 0x800FB000, above the game's sections, which keep their N64 addresses: main's data and BSS
 *   at 0x8002BE30 to 0x8007FCE0, the overlays' at 0x800C5AD0 to 0x800FAFA0. game_vars.ld, which the build writes from
 *   the decompilation's map (tools/psx/game_vars_psx.py), names every game variable there.
 * - The program must end below the stack (main.c checks it as well). */
ENTRY(_start)

MEMORY {
	APP_RAM (rwx) : ORIGIN = 0x800FB000, LENGTH = 0x801F8000 - 0x800FB000
}

INCLUDE game_vars.ld

SECTIONS {
	.text : {
		__text_start = .;
		*(.text .text.* .gnu.linkonce.t.*)
		*(.plt .MIPS.stubs)
	} > APP_RAM
	.rodata : {
		*(.rodata .rodata.* .gnu.linkonce.r.*)
	} > APP_RAM

	.ctors : ALIGN(16) {
		__CTOR_LIST__ = .;
		LONG(((__CTOR_END__ - __CTOR_LIST__) / 4) - 2)
		KEEP(*(SORT(.ctors.*)))
		KEEP(*(.ctors))
		LONG(0)
		__CTOR_END__ = .;
	} > APP_RAM
	.dtors : ALIGN(16) {
		__DTOR_LIST__ = .;
		LONG(((__DTOR_END__ - __DTOR_LIST__) / 4) - 2)
		KEEP(*(SORT(.dtors.*)))
		KEEP(*(.dtors))
		LONG(0)
		__DTOR_END__ = .;
	} > APP_RAM

	.data : {
		*(.data .data.* .gnu.linkonce.d.*)
	} > APP_RAM

	HIDDEN(_gp = ALIGN(16) + 0x7ff0);
	.sdata : {
		*(.sdata .sdata.* .gnu.linkonce.s.*)
	} > APP_RAM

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
