#include "theft.h"

/* Legitimate pump-out is fast but scheduled. Thieves are fast and nocturnal.
 * Threshold sits above normal consumption (a busy kitchen never *drops*) and
 * below a truck pump-out rate, so the discriminator is context, not slope. */
#define DROP_MM_PER_HOUR_ALARM 400

void theft_init(theft_ctx_t *ctx) {
    ctx->prev_level_mm = 0;
    ctx->prev_time_s   = 0;
    ctx->have_prev     = 0;
}

int theft_evaluate(theft_ctx_t *ctx,
                   uint16_t level_mm,
                   uint32_t time_s,
                   int motion_latched,
                   int within_service_window)
{
    int alarm = 0;

    if (ctx->have_prev && time_s > ctx->prev_time_s) {
        uint32_t dt_s = time_s - ctx->prev_time_s;
        if (level_mm < ctx->prev_level_mm) {
            uint32_t drop = (uint32_t)(ctx->prev_level_mm - level_mm);
            uint32_t rate = (drop * 3600u) / dt_s;    /* mm per hour */

            if (rate >= DROP_MM_PER_HOUR_ALARM) {
                /* Fast drop. Scheduled service explains it; nothing else does. */
                if (!within_service_window) alarm = 1;
                /* Motion during a fast drop raises confidence but is not
                 * required: a quiet siphon still empties the tank. */
                if (motion_latched && !within_service_window) alarm = 1;
            }
        }
    }

    ctx->prev_level_mm = level_mm;
    ctx->prev_time_s   = time_s;
    ctx->have_prev     = 1;
    return alarm;
}