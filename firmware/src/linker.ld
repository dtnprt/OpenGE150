/* GE150 custom firmware - i.MX RT1052, XIP from FlexSPI QSPI-NOR (4 MB)
 * 0x60000000  stock boot header (FCB 0x0, IVT 0x1000, BootData, DCD) - 8 KB
 * 0x60002000  vector table (IVT entry points here), code, rodata
 * FlexRAM set up in Reset_Handler like stock: ITCM 128 KB, DTCM 320 KB, OCRAM 64 KB
 * ITCM 0x00000000 : .ramfunc (audio ISR / DSP)
 * DTCM 0x20000000 : .data .bss (NAM state ~100 KB) stack
 * OCRAM 0x20200000: .ocram (NOINIT)
 * SDRAM 0x80000000 (32 MB, set up by DCD)   : .sdram (NOINIT)
 */
ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x60000000, LENGTH = 4M
  ITCM  (rwx) : ORIGIN = 0x00000000, LENGTH = 128K
  DTCM  (rw)  : ORIGIN = 0x20000000, LENGTH = 320K
  OCRAM (rw)  : ORIGIN = 0x20200000, LENGTH = 64K
  SDRAM (rw)  : ORIGIN = 0x80000000, LENGTH = 32M
}

__stack_size = 16K;

SECTIONS
{
  .boot_hdr 0x60000000 :
  {
    KEEP(*(.boot_hdr))
  } > FLASH

  .vectors 0x60002000 :
  {
    __vector_table = .;
    KEEP(*(.vectors))
  } > FLASH

  .text :
  {
    *(.text .text.*)
    *(.rodata .rodata.*)
    . = ALIGN(4);
  } > FLASH

  .ARM.exidx : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) } > FLASH

  .ramfunc : ALIGN(8)
  {
    __ramfunc_start = .;
    *(.ramfunc .ramfunc.*)
    . = ALIGN(8);
    __ramfunc_end = .;
  } > ITCM AT > FLASH
  __ramfunc_load = LOADADDR(.ramfunc);

  .data : ALIGN(8)
  {
    __data_start = .;
    *(.data .data.*)
    . = ALIGN(8);
    __data_end = .;
  } > DTCM AT > FLASH
  __data_load = LOADADDR(.data);

  .bss (NOLOAD) : ALIGN(8)
  {
    __bss_start = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(8);
    __bss_end = .;
  } > DTCM

  .stack (NOLOAD) : ALIGN(8)
  {
    . += __stack_size;
    __stack_top = .;
  } > DTCM

  .ocram (NOLOAD) : { *(.ocram .ocram.*) } > OCRAM
  .sdram (NOLOAD) : { *(.sdram .sdram.*) } > SDRAM

  __image_end = LOADADDR(.data) + SIZEOF(.data);
}
