#include "hardware/resets.h"
#include "hardware/structs/clocks.h"
#include "hardware/clocks.h"
#include "hardware/regs/clocks.h"
#include "pico/stdlib.h"
#include "context.h"
#include "pico/platform.h"            // __disable_irq()
#include "hardware/regs/addressmap.h"
#include "hardware/regs/m0plus.h"
#include "hardware/structs/scb.h"

__attribute__((noreturn, noinline))
void jump_to_image(uint32_t offset)
{
    uint32_t app_base = XIP_BASE + offset;
    // A fresh SDK startup must not inherit the old live USB controller.
    // No USB printf here: USB is intentionally disconnected during switching.
    __asm volatile ("cpsid i" ::: "memory");
    reset_block(RESETS_RESET_USBCTRL_BITS);
    // Restore the clock sources expected by a cold SDK startup before it
    // touches XOSC/PLLs. First SYS -> REF, then REF -> ROSC. Doing this in
    // the opposite order can change the input of a live system PLL path.
    hw_clear_bits(&clocks_hw->clk[clk_sys].ctrl, CLOCKS_CLK_SYS_CTRL_SRC_BITS);
    while (clocks_hw->clk[clk_sys].selected != 1u) tight_loop_contents();
    hw_clear_bits(&clocks_hw->clk[clk_ref].ctrl, CLOCKS_CLK_REF_CTRL_SRC_BITS);
    while (clocks_hw->clk[clk_ref].selected != 1u) tight_loop_contents();
    // Disable SysTick (no CMSIS needed)
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CSR_OFFSET) = 0;
    *(volatile uint32_t *)(PPB_BASE + M0PLUS_SYST_CVR_OFFSET) = 0;
    // Clear & disable NVIC interrupts
    for (int i = 0; i < 1; ++i) {
        *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICER_OFFSET + i*4) = 0xFFFFFFFFu;
        *(volatile uint32_t *)(PPB_BASE + M0PLUS_NVIC_ICPR_OFFSET + i*4) = 0xFFFFFFFFu;
    }
    // Clear pending SysTick and PendSV exceptions as well as external IRQs.
    scb_hw->icsr = (1u << 25) | (1u << 27);
    const uint32_t *vt = (const uint32_t *)app_base;
    uint32_t msp   = vt[0];
    uint32_t reset = vt[1];
    __asm volatile("dsb 0xF; isb 0xF" ::: "memory");
    scb_hw->vtor = app_base;                // VTOR without CMSIS
    __asm volatile("dsb 0xF; isb 0xF" ::: "memory");
    // No C code after replacing the stack pointer: branch in the same asm block.
    __asm volatile ("msr msp, %0\n"
                    "cpsie i\n"
                    "bx %1\n" :: "r"(msp), "r"(reset) : "memory");
    __builtin_unreachable();
}
