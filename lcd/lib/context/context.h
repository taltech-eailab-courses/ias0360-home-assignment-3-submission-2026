#ifndef CONTEXT_H
#define CONTEXT_H

// RP2040 QSPI flash layout (2 MB total: 0x10000000 .. 0x101FFFFF):
//   App 1 (digit_recognition):  flashed at 0x10000000 (256-byte .boot2 + vectors at 0x10000100)
//   App 2 (letter_recognition): flashed at 0x10140000 (no .boot2, vectors directly at 0x10140000)
#define APP1_OFFSET 0x100u
#define APP2_OFFSET 0x140000u

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "hardware/regs/xip.h"
#include "hardware/structs/scb.h"
#include "pico/stdlib.h"

typedef void (*app_entry_t)(void);

void jump_to_image(uint32_t offset);

#ifdef __cplusplus
}
#endif

#endif  // CONTEXT_H
