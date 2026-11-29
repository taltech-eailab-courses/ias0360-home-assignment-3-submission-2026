#ifndef CONTEXT_H
#define CONTEXT_H

// Flash offsets of the two images (must match ldscripts/*_memmap.ld)
#define GESTURE_APP_OFFSET 0x0u
#define LETTER_APP_OFFSET 0x100000u

#ifdef __cplusplus
extern "C" {
#endif
#include "pico/stdlib.h"
#include "hardware/structs/scb.h"   // scb_hw
#include "hardware/regs/xip.h"      // XIP_BASE
#include <stdint.h>

typedef void (*app_entry_t)(void);

void jump_to_image(uint32_t offset);

#ifdef __cplusplus
}
#endif

#endif // CONTEXT_H