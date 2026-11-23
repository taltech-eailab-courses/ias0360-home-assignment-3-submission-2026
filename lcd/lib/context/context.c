#include "context.h"

#include "hardware/regs/addressmap.h"
#include "hardware/regs/m0plus.h"

bool image_available(uint32_t offset)
{
    if (offset != MNIST_APP_OFFSET && offset != OCR_APP_OFFSET) return false;
    const uint32_t base = XIP_BASE + offset;
    const uint32_t limit = offset == MNIST_APP_OFFSET ? XIP_BASE + 512u * 1024u
                                                     : XIP_BASE + PICO_FLASH_SIZE_BYTES;
    const volatile uint32_t *vectors = (const volatile uint32_t *)base;
    const uint32_t stack = vectors[0];
    const uint32_t reset = vectors[1];
    return stack > SRAM_BASE && stack <= SRAM_END && (stack & 7u) == 0 &&
           (reset & 1u) != 0 && (reset & ~1u) >= base && (reset & ~1u) < limit;
}

__attribute__((noreturn, noinline))
void jump_to_image(uint32_t offset)
{
    const uint32_t base = XIP_BASE + offset;
    const uint32_t *vectors = (const uint32_t *)base;
    const uint32_t stack = vectors[0];
    const uint32_t reset = vectors[1];

    __asm volatile("cpsid i" ::: "memory");
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CSR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CVR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICER_OFFSET) = UINT32_MAX;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICPR_OFFSET) = UINT32_MAX;
    scb_hw->vtor = base;
    __asm volatile(
        "dsb\n"
        "isb\n"
        "msr msp, %0\n"
        "cpsie i\n"
        "bx %1\n"
        :: "r"(stack), "r"(reset) : "memory");
    __builtin_unreachable();
}
