#ifndef HAL_DOWNLINK_H
#define HAL_DOWNLINK_H

/* Commands pushed down to the device. On real hardware these arrive as MQTT
 * messages after an uplink; in the sim they arrive from the dashboard.
 * Returns 1 and fills buf if a command is pending, else 0. */
int hal_downlink_poll(char *buf, unsigned buflen);

#endif