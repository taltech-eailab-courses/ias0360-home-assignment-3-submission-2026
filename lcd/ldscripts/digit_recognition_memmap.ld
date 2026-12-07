/* RP2350 (Pico 2 W) linker script for Sub-application 1 (digit_recognition)
   Occupies first 1280 KB of flash: 0x10000000 .. 0x10140000 */
INCLUDE "set_memory_locations.incl"

MEMORY
{
    FLASH(rx) : ORIGIN = 0x10000000, LENGTH = 1280k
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
