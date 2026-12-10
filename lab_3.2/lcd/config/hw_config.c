// Onboard LCD microSD in SDIO mode: CMD GP18, D0..D3 GP19..22, CLK GP5.
// PIO source defines CLK offset 18: (19 + 18) % 32 == 5.
#include <assert.h>
#include "hw_config.h"
static sd_sdio_if_t interfaces[] = {{
    .CMD_gpio = 18, .D0_gpio = 19,
    .SDIO_PIO = pio0, .DMA_IRQ_num = DMA_IRQ_1,
    .baud_rate = 1000000
}};
static sd_card_t cards[] = {{
    .type = SD_IF_SDIO, .sdio_if_p = &interfaces[0], .use_card_detect = false
}};
size_t sd_get_num(void) { return count_of(cards); }
sd_card_t *sd_get_by_num(size_t n) { return n < count_of(cards) ? &cards[n] : NULL; }
