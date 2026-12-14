#include "context.h"

#include "hardware/regs/addressmap.h"
#include "hardware/regs/m0plus.h"
#include "hardware/structs/watchdog.h"
#include "hardware/watchdog.h"

#define BOOT_LETTER_MAGIC 0x4C455454u

void reboot_into_image(uint32_t offset)
{
    // Reboot through boot ROM and boot2 to reset peripheral state and set up XIP.
    watchdog_hw->scratch[0] = offset == OCR_APP_OFFSET ? BOOT_LETTER_MAGIC : 0;
    watchdog_reboot(0, 0, 10);
    for (;;) tight_loop_contents();
}

static bool image_has_vectors(uint32_t offset)
{
    const uint32_t base = XIP_BASE + offset;
    const uint32_t *vectors = (const uint32_t *)base;
    const uint32_t stack = vectors[0], reset = vectors[1];
    return stack > 0x20000000u && stack <= 0x20042000u &&
           (reset & 1u) && reset >= base && reset < 0x10200000u;
}

int dispatch_boot_image(void)
{
    const bool boot_letter = watchdog_hw->scratch[0] == BOOT_LETTER_MAGIC;
    watchdog_hw->scratch[0] = 0;
    if (!image_has_vectors(OCR_APP_OFFSET)) return -1;
    if (boot_letter) jump_to_image(OCR_APP_OFFSET);
    return 0;
}

void jump_to_image(uint32_t offset)
{
    if (!image_has_vectors(offset)) return;
    const uint32_t base = XIP_BASE + offset;
    const uint32_t *vectors = (const uint32_t *)base;
    const uint32_t stack = vectors[0], reset = vectors[1];

    // The course vector-table handoff, before either application opens USB or LCD.
    __asm volatile("cpsid i" ::: "memory");
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CSR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CVR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICER_OFFSET) = UINT32_MAX;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICPR_OFFSET) = UINT32_MAX;
    scb_hw->vtor = base;
    __asm volatile("dsb\n isb\n msr msp, %0\n cpsie i\n bx %1"
                   :: "r"(stack), "r"(reset) : "memory");
    __builtin_unreachable();
}
