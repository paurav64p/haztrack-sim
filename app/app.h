#ifndef APP_H
#define APP_H
#include <stdint.h>

typedef enum {
    ST_BOOT = 0, ST_SELFTEST, ST_IDLE_SLEEP, ST_MEASURE,
    ST_EVALUATE, ST_UPLINK, ST_FAULT_BACKOFF, ST_COUNT
} app_state_t;

typedef enum {
    RC_NONE = 0, RC_POWER_ON, RC_SELFTEST_PASS, RC_WAKE_TIMER, RC_MEASURE_OK,
    RC_NO_UPLINK_DUE, RC_UPLINK_DUE, RC_UPLINK_OK, RC_THEFT_SUSPECTED,
    RC_NO_COVERAGE, RC_QUEUE_DRAINED, RC_FORCED, RC_COUNT
} app_reason_t;

void        app_init(void);
void        app_step(void);
app_state_t app_get_state(void);
uint32_t    app_uptime_s(void);
uint16_t    app_level_mm(void);
unsigned    app_queue_depth(void);

const char *app_state_name(app_state_t s);
const char *app_reason_name(app_reason_t r);

#endif