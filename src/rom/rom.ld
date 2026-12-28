/*
 * special linker script that generates LXA ROMs
 *
 */

MEMORY
{
    ram (rwx) : ORIGIN = 0x00000400, LENGTH = 0xfc00  /*  63 kB RAM at 0x400 (right behind the exception vectors) - 0x0400-0x0ffff */
    rom (rx)  : ORIGIN = 0x00F80000, LENGTH = 0x80000 /* 512 kB system ROM at 0x00f80000-0x00ffffff */
    /*invalid (rwx) : org = 0xdead0000 , l = 0x100*/
}

OUTPUT_FORMAT("amiga")
/*OUTPUT_FORMAT(binary)*/
OUTPUT_ARCH(m68k)

/*SEARCH_DIR("/opt/amiga/m68k-amigaos/lib");*/

SECTIONS
{
    .text   :
        {
            *romhdr.o(.text)
            /* in front of $F80B16, whatever fits; too much here is an error */
            *exceptions.o(.text)
            *bcpl_cli.o(.text)
            *amath.o(.text)
            . = 0xB14;          /* sections begin at multiples of 4; vec03.s says why */
            *vec03.o(.text)
            *(.text*)
            *(.rodata*)
            __data_start__ = .;
            *(.data*)
            __data_end__ = .;
        } > rom
    .bss    :
        {
            __bss_start__ = .;
            *(.bss*)
            __bss_end__ = .;
        } > ram
}

/*
SECTIONS
{
    .text   :
        {
            *(.text*)
        } > rom
    .rodata :
        {
            *(.rodata*)
        } > rom
    __data_rom_start__ = .;
    .data   :
        {
            __data_start__ = .;
            *(.data*)
            __data_end__ = .;
        } > rom
    .bss    :
        {
            __bss_start__ = .;
            *(.bss*)
            __bss_end__ = .;
        } > ram
}
*/

