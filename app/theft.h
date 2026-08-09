#ifndef THEFT_H
#define THEFT_H
#include <stdint.h>

/* A 280 mm drop at 11:00 on a pickup day is revenue. The same drop at 03:12
 * on a Tuesday is theft. Level alone cannot tell them apart, so this fuses
 * drop rate, accelerometer motion, and time-of-day context. */
typedef struct {
    uint16_t prev_level_mm;
    uint32_t prev_time_s;
    int      have_prev;
} theft_ctx_t;

void theft_init(theft_ctx_t *ctx);

/* Returns 1 if this reading looks like theft. */
int theft_evaluate(theft_ctx_t *ctx,
                   uint16_t level_mm,
                   uint32_t time_s,
                   int motion_latched,
                   int within_service_window);

#endif