#ifndef CONTEXT_H
#define CONTEXT_H

#if defined(PICO_RP2350) && PICO_RP2350
// On RP2350 (Pico 2 W), vector table is placed directly at flash origin (no 256-byte boot2 prefix)
#define CONTEXT_SWITCHER_OFFSET 0x0u
#define MNIST_APP_OFFSET        0x0u
#else
// On RP2040 (Pico W), 256-byte boot2 precedes the vector table
#define CONTEXT_SWITCHER_OFFSET 0x100u
#define MNIST_APP_OFFSET        0x100u
#endif

#define OCR_APP_OFFSET          0x140000u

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
