#ifndef CONTEXT_H
#define CONTEXT_H

#define CONTEXT_SWITCHER_OFFSET 0x100u
#define APP1_OFFSET 0x10000100  // vector table; boot2 occupies the first 256 bytes of flash
#define APP2_OFFSET 0x10140000

#define CORE1_EXIT_FLAG 0xDEADBEEFu

#ifdef __cplusplus
extern "C" {
#endif

#include "pico/stdlib.h"
#include "hardware/structs/scb.h"
#include "hardware/regs/xip.h"
#include "hardware/regs/addressmap.h"
#include "hardware/regs/m0plus.h"
#include <stdint.h>

typedef void (*app_entry_t)(void);

void jump_to_image(uint32_t offset);

#ifdef __cplusplus
}
#endif

#endif // CONTEXT_H
