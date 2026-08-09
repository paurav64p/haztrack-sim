#ifndef HAL_TIME_H
#define HAL_TIME_H
#include <stdint.h>

/* Milliseconds since boot. On the sim target this is virtual time that can be
 * fast-forwarded; on STM32 it is a SysTick counter. app/ must never care. */
uint64_t hal_time_ms(void);

/* Low-power sleep. Sim: advances the virtual clock instantly.
 * STM32: will eventually enter STOP2 and wake on RTC. */
void hal_time_sleep_ms(uint32_t ms);

#endif