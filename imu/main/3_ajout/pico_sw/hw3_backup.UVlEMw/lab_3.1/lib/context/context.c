#include "context.h"
#include "hardware/regs/addressmap.h"
#include "hardware/regs/m0plus.h"
__attribute__((noreturn,noinline)) void jump_to_image(uint32_t offset) {
    uint32_t base = XIP_BASE + offset;
    const uint32_t *vt = (const uint32_t *)base;
    uint32_t msp = vt[0], reset = vt[1];
    __asm volatile("cpsid i" ::: "memory");
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CSR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CVR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICER_OFFSET) = 0xffffffffu;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICPR_OFFSET) = 0xffffffffu;
    *(volatile uint32_t *)(PPB_BASE + 0xed04u) = (1u<<25) | (1u<<27);
    scb_hw->vtor = base;
    __asm volatile("dsb\nisb\nmsr msp, %0\ncpsie i\nbx %1" :: "r"(msp), "r"(reset) : "memory");
    __builtin_unreachable();
}
