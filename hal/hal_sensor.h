#ifndef HAL_SENSOR_H
#define HAL_SENSOR_H
#include <stdint.h>

/* Raw, uncompensated distance from the ToF module to the oil surface, in mm.
 * This is what the hardware actually gives you. Turning it into a trustworthy
 * level is app/ work: speed-of-sound compensation, filtering, foam rejection. */
uint16_t hal_sensor_read_echo_mm(void);

/* Tenths of a degree C. Needed because speed of sound moves ~0.17%/C. */
int16_t hal_sensor_read_temp_c10(void);

/* Latched wake-on-motion flag from the accelerometer INT1 line. Reading clears. */
int hal_sensor_motion_latched(void);

#endif