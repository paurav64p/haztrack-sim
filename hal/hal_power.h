#ifndef HAL_POWER_H
#define HAL_POWER_H
#include <stdint.h>

/* Coulomb counting in firmware. app/ declares what it is doing and for how
 * long, using currents taken from datasheets; the port integrates. Same call
 * on both targets, so the sim's battery projection and the real device's
 * self-estimate come from one code path. */
void     hal_power_draw(uint32_t microamps, uint32_t ms);
uint32_t hal_power_used_uah(void);

#endif