/* RP2350 (Pico 2 W) linker script for Sub-application 2 (letter_recognition)
   Starts at offset 0x140000 (0x10140000), occupying remaining 2816 KB of 4 MB flash */
INCLUDE "set_memory_locations.incl"

MEMORY
{
    FLASH(rx) : ORIGIN = 0x10140000, LENGTH = 2816k
}

INCLUDE "memory_psram.incl"
INCLUDE "memory_xip_ram.incl"
INCLUDE "memory_ram.incl"
INCLUDE "memory_scratch.incl"
INCLUDE "memory_generated.incl"
INCLUDE "memory_extra.incl"
INCLUDE "memory_aliases_flash.incl"

ENTRY(_entry_point)

INCLUDE "sections_default.incl"
