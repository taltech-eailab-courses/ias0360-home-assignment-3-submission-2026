#include <stdio.h>
#include "pico/stdlib.h"
#include "context.h"
#include "hardware/resets.h"
#include "hardware/watchdog.h"
#include "pico/platform.h"
#include "hardware/regs/addressmap.h"
#include "hardware/structs/scb.h"

#if defined(PICO_RP2350) && PICO_RP2350
#include "hardware/regs/m33.h"
#else
#include "hardware/regs/m0plus.h"
#endif

typedef void (*entry_t)(void);

__attribute__((noreturn, noinline))
void jump_to_image(uint32_t offset)
{
    uint32_t app_base = XIP_BASE + offset;
    printf("Jumping to image at address 0x%08lX\n", (unsigned long)app_base);
    stdio_flush();

    __asm volatile ("cpsid i" ::: "memory");

    // Hold USBCTRL in reset briefly so the host sees a clean USB disconnect and re-enumerates the target image,
    // and reset PIO0/PIO1/DMA so background CYW43/SDIO engines do not keep running across images.
    reset_block(RESETS_RESET_USBCTRL_BITS | RESETS_RESET_PIO0_BITS | RESETS_RESET_PIO1_BITS | RESETS_RESET_DMA_BITS);
    busy_wait_ms(100);
    unreset_block_wait(RESETS_RESET_PIO0_BITS | RESETS_RESET_PIO1_BITS | RESETS_RESET_DMA_BITS);

#if defined(PICO_RP2350) && PICO_RP2350
    // Disable SysTick on Cortex-M33
    *(volatile uint32_t *)(PPB_BASE + M33_SYST_CSR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M33_SYST_CVR_OFFSET) = 0;

    // Clear & disable all NVIC interrupts (RP2350 supports up to 52 IRQs -> 2 words, clear 16 words safely)
    for (int i = 0; i < 16; ++i) {
        *(volatile uint32_t *)(PPB_BASE + M33_NVIC_ICER0_OFFSET + i * 4) = 0xFFFFFFFFu;
        *(volatile uint32_t *)(PPB_BASE + M33_NVIC_ICPR0_OFFSET + i * 4) = 0xFFFFFFFFu;
    }

    // Reset MSPLIM and CONTROL so target MSP won't trigger stack limit faults
    __asm volatile("msr msplim, %0" :: "r"(0u) : "memory");
    __asm volatile("msr control, %0" :: "r"(0u) : "memory");
#else
    // Disable SysTick on Cortex-M0+
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CSR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CVR_OFFSET) = 0;

    // Clear & disable NVIC interrupts
    for (int i = 0; i < 8; ++i) {
        *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICER_OFFSET + i * 4) = 0xFFFFFFFFu;
        *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICPR_OFFSET + i * 4) = 0xFFFFFFFFu;
    }
#endif

    const uint32_t *vt = (const uint32_t *)app_base;
    uint32_t msp   = vt[0];
    uint32_t reset = vt[1];

    __asm volatile("dsb 0xF; isb 0xF" ::: "memory");
    scb_hw->vtor = app_base;
    __asm volatile("dsb 0xF; isb 0xF" ::: "memory");
    __asm volatile("msr msp, %0" :: "r"(msp) : "memory");
    __asm volatile("dsb 0xF; isb 0xF" ::: "memory");
    __asm volatile("cpsie i" ::: "memory");

    ((entry_t)reset)();
    __builtin_unreachable();
}
