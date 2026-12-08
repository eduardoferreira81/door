#include "user_layout.h"

ENTRY(_start)
PHDRS {
  rx PT_LOAD FLAGS(5);
  rw PT_LOAD FLAGS(6);
}
SECTIONS {
  . = DOOR_USER_TEXT;
  .text : {
    KEEP(*(.text.start))
    *(.text .text.*)
    *(.rodata .rodata.*)
  } :rx
  ASSERT(_start == DOOR_USER_TEXT, "entry must start the executable page")
  ASSERT(SIZEOF(.text) <= 4096, "code exceeds one page")

  . = DOOR_USER_DATA_ADDR;
  .data : { *(.data .data.*) } :rw
  .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :rw
  ASSERT(ADDR(.data) == DOOR_USER_DATA_ADDR, "data must start the writable page")
  ASSERT(. <= DOOR_USER_DATA_ADDR + 4096, "data and BSS exceed one page")

  /DISCARD/ : { *(.comment) *(.note*) }
}
