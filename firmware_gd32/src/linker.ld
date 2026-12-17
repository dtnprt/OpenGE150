/* GD32F103RET6: 512 KB Flash, 64 KB SRAM.
 * Ladeadresse 0x08004000 (nicht 0x08000000!): der Mooer-Bootloader (0x08000000-0x08003FFF,
 * bleibt unangetastet) erwartet die App dort und wird über den normalen USB-Update-Kanal
 * aufgespielt (re/tools/update_protocol.py), nicht über SWD. */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08004000, LENGTH = 496K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}

ENTRY(Reset_Handler)

SECTIONS
{
    .isr_vector : {
        KEEP(*(.isr_vector))
    } > FLASH

    .text : {
        *(.text*)
        *(.rodata*)
    } > FLASH

    _etext = .;

    .data : AT (_etext) {
        _sdata = .;
        *(.ramfunc*)
        *(.data*)
        _edata = .;
    } > RAM

    .bss : {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        _ebss = .;
    } > RAM

    ._user_heap_stack : {
        . = ALIGN(8);
        . = . + 0x1000; /* 4 KB Stack als Mindestreserve */
        . = ALIGN(8);
    } > RAM

    _estack = ORIGIN(RAM) + LENGTH(RAM);
}
