#include "pico/stdlib.h"
#include "context.h"
#include "hardware/watchdog.h"
#include "hardware/regs/addressmap.h"
#include "hardware/regs/m0plus.h"
#include "hardware/structs/scb.h"

__attribute__((noreturn, noinline))
void jump_to_image(uint32_t offset)
{
    uint32_t app_base = XIP_BASE + offset;

    // Read the target vector table
    const uint32_t *vt = (const uint32_t *)app_base;

    uint32_t msp = vt[0];
    uint32_t reset = vt[1];

    // Disable interrupts
    __asm volatile("cpsid i" ::: "memory");

    // Disable SysTick
    *(volatile uint32_t *)
        (PPB_BASE + M0PLUS_SYST_CSR_OFFSET) = 0;

    *(volatile uint32_t *)
        (PPB_BASE + M0PLUS_SYST_CVR_OFFSET) = 0;

    // Disable and clear NVIC interrupts
    *(volatile uint32_t *)
        (PPB_BASE + M0PLUS_NVIC_ICER_OFFSET)
        = 0xFFFFFFFFu;

    *(volatile uint32_t *)
        (PPB_BASE + M0PLUS_NVIC_ICPR_OFFSET)
        = 0xFFFFFFFFu;

    // Clear pending SysTick and PendSV
    *(volatile uint32_t *)(PPB_BASE + 0xED04u)
        = (1u << 25) | (1u << 27);

    // Set the new vector table
    scb_hw->vtor = app_base;

    __asm volatile("dsb\nisb" ::: "memory");

    // Set the new stack and branch directly
    __asm volatile(
        "msr msp, %0\n"
        "cpsie i\n"
        "bx %1\n"
        :
        : "r"(msp), "r"(reset)
        : "memory"
    );

    __builtin_unreachable();
}