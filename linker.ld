/* Mini OS linker script - TI Stellaris LM3S6965 (Cortex-M3, as emulated by QEMU) */
MEMORY
{
  FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 256K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}

_estack      = ORIGIN(RAM) + LENGTH(RAM);   /* MSP: used by exception handlers */
_msp_size    = 2K;

SECTIONS
{
  .text : {
    KEEP(*(.vectors))
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > FLASH

  _sidata = LOADADDR(.data);
  .data : {
    . = ALIGN(4); _sdata = .;
    *(.data*)
    . = ALIGN(4); _edata = .;
  } > RAM AT > FLASH

  .bss : {
    . = ALIGN(8); _sbss = .;
    *(.bss*) *(COMMON)
    . = ALIGN(8); _ebss = .;
  } > RAM

  /* Everything between .bss and the MSP stack is the kernel heap */
  . = ALIGN(16);
  _heap_start = .;
  _heap_end   = _estack - _msp_size;
}
