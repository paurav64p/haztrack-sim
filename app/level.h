#ifndef LEVEL_H
#define LEVEL_H
#include <stdint.h>

#define TANK_HEIGHT_MM 1200

/* Speed of sound moves about 0.17%/C. A ToF module calibrated at 20 C reads
 * ~9% long at -31 C, which on this tank is ~100 mm: five times the +/-2 cm
 * accuracy budget (R2). Compensation is not optional in Calgary. */
uint16_t level_compensate(uint16_t echo_mm, int16_t temp_c10);

/* Median-of-5 across the sample window, to reject slosh and spurious echoes. */
void     level_filter_push(uint16_t level_mm);
uint16_t level_filter_median(void);
int      level_filter_ready(void);
void     level_filter_reset(void);

#endif