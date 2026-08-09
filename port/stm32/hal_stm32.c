/* STM32L432KC port. Registers poked directly so the hardware boundary stays
 * visible; nothing here is hidden behind a vendor abstraction. */
#include "hal_time.h"
#include "hal_log.h"
#include <stdint.h>

#define PERIPH_BASE   0x40000000UL
#define AHB2_BASE     (PERIPH_BASE + 0x08000000UL)
#define RCC_BASE      (AHB2_BASE  + 0x00001000UL)
#define GPIOA_BASE    (AHB2_BASE  + 0x00000000UL)
#define USART2_BASE   (PERIPH_BASE + 0x00004400UL)

#define REG(x) (*(volatile uint32_t *)(x))
#define RCC_AHB2ENR   REG(RCC_BASE + 0x4C)
#define RCC_APB1ENR1  REG(RCC_BASE + 0x58)
#define GPIOA_MODER   REG(GPIOA_BASE + 0x00)
#define GPIOA_AFRL    REG(GPIOA_BASE + 0x20)
#define USART2_CR1    REG(USART2_BASE + 0x00)
#define USART2_BRR    REG(USART2_BASE + 0x0C)
#define USART2_ISR    REG(USART2_BASE + 0x1C)
#define USART2_TDR    REG(USART2_BASE + 0x28)

#define SYST_CSR  REG(0xE000E010UL)
#define SYST_RVR  REG(0xE000E014UL)

static volatile uint64_t s_ticks_ms = 0;

void SysTick_Handler(void) { s_ticks_ms++; }

static void uart2_init(void) {
    RCC_AHB2ENR  |= (1U << 0);          /* GPIOA clock  */
    RCC_APB1ENR1 |= (1U << 17);         /* USART2 clock */
    GPIOA_MODER  &= ~(3U << (2 * 2));
    GPIOA_MODER  |=  (2U << (2 * 2));   /* PA2 -> alternate function */
    GPIOA_AFRL   |=  (7U << (4 * 2));   /* AF7 = USART2_TX */
    USART2_BRR    = 4000000UL / 115200UL;
    USART2_CR1    = (1U << 3) | (1U << 0);   /* TE | UE */
}

void hal_log_putc(char c) {
    while (!(USART2_ISR & (1U << 7))) { }   /* wait TXE */
    USART2_TDR = (uint32_t)c;
}

void hal_log_puts(const char *s) {
    while (*s) hal_log_putc(*s++);
}

uint64_t hal_time_ms(void) { return s_ticks_ms; }

void hal_time_sleep_ms(uint32_t ms) {
    /* TODO Stage 2+: replace busy-wait with STOP2 + RTC wake.
     * Busy-waiting here costs ~5 mA and would miss the 5-year target by two
     * orders of magnitude. Left deliberately visible rather than silently wrong. */
    uint64_t target = s_ticks_ms + ms;
    while (s_ticks_ms < target) { __asm__ volatile("wfi"); }
}

void board_init(void) {
    uart2_init();
    SYST_RVR = 4000UL - 1UL;            /* 4 MHz MSI -> 1 ms */
    SYST_CSR = 0x07;                    /* enable, tickint, core clock */
}
