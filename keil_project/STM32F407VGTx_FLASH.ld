ENTRY(Reset_Handler)

MEMORY
{
  /* Sector 0 keeps the reset/NVIC vector table at the device boot address. */
  VECTORS (rx): ORIGIN = 0x08000000, LENGTH = 16K
  /* Sectors 1 and 2 are the dual-slot calculator-state journal. */
  USER0 (r)   : ORIGIN = 0x08004000, LENGTH = 16K
  USER1 (r)   : ORIGIN = 0x08008000, LENGTH = 16K
  /* Firmware executable/loadable sections start at sector 3. */
  FLASH (rx)  : ORIGIN = 0x0800C000, LENGTH = 0xF4000
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
  CCM   (rw)  : ORIGIN = 0x10000000, LENGTH = 64K
}

_estack = ORIGIN(RAM) + LENGTH(RAM);
_Min_Heap_Size = 0x000;
_Min_Stack_Size = 0x3ee0;

SECTIONS
{
  .isr_vector : { . = ALIGN(4); KEEP(*(.isr_vector)) . = ALIGN(4); } >VECTORS
  .text :
  {
    . = ALIGN(4);
    *(.text .text*)
    *(.rodata .rodata*)
    KEEP(*(.init)) KEEP(*(.fini))
    . = ALIGN(4);
    _etext = .;
  } >FLASH
  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH
  .ARM.exidx :
  {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >FLASH
  _sidata = LOADADDR(.data);
  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data .data*)
    . = ALIGN(4);
    _edata = .;
  } >RAM AT> FLASH
  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss .bss*) *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM
  ._user_heap_stack (NOLOAD) :
  {
    . = ALIGN(8);
    PROVIDE(end = .); PROVIDE(_end = .);
    . += _Min_Heap_Size;
    . += _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM
  .ccm_noinit (NOLOAD) :
  {
    . = ALIGN(32);
    D991_NATIVE_EXEC_START = .;
    *(.ccm_noinit)
    *(.ccm_noinit.*)
    D991_NATIVE_EXEC_END = .;
    . = ALIGN(32);
  } >CCM
  /DISCARD/ : { *(.note.GNU-stack) }
}

PROVIDE(D991_NATIVE_EXEC_CAPACITY = 64K);
PROVIDE(D991_USER_FLASH_SLOT0 = ORIGIN(USER0));
PROVIDE(D991_USER_FLASH_SLOT1 = ORIGIN(USER1));
ASSERT(ORIGIN(FLASH) == 0x0800C000, "firmware must start after reserved user-data sectors");
ASSERT(SIZEOF(.isr_vector) <= LENGTH(VECTORS), "vector table exceeds sector 0");
ASSERT(D991_NATIVE_EXEC_END - D991_NATIVE_EXEC_START <= D991_NATIVE_EXEC_CAPACITY,
       "native executable SRAM reservation exceeded");
