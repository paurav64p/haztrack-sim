#ifndef HAL_LOG_H
#define HAL_LOG_H

/* One byte sink. Sim writes to stdout, STM32 writes to USART2.
 * Deliberately narrow: no printf in the HAL, formatting lives in app/. */
void hal_log_putc(char c);
void hal_log_puts(const char *s);

#endif