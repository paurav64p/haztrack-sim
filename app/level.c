#include "level.h"

#define WINDOW 5

static uint16_t s_win[WINDOW];
static unsigned s_count = 0;
static unsigned s_next  = 0;

uint16_t level_compensate(uint16_t echo_mm, int16_t temp_c10) {
    /* c(T) = 331.3 + 0.606*T m/s, T in DEGREES. temp_c10 is tenths, so the
     * divisor is 1000 (100 to undo the tenths, 10 to keep c scaled x10).
     * Module assumes 20 C internally. */
    int32_t t10   = temp_c10;
    int32_t c_x10 = 3313 + (606 * t10) / 1000;  /* m/s x10 at T */
    int32_t c20   = 3434;                       /* m/s x10 at 20 C */

    int32_t corrected = ((int32_t)echo_mm * c_x10) / c20;
    if (corrected < 0) corrected = 0;
    if (corrected > TANK_HEIGHT_MM) corrected = TANK_HEIGHT_MM;

    return (uint16_t)(TANK_HEIGHT_MM - corrected);
}

void level_filter_reset(void) { s_count = 0; s_next = 0; }

void level_filter_push(uint16_t level_mm) {
    s_win[s_next] = level_mm;
    s_next = (s_next + 1) % WINDOW;
    if (s_count < WINDOW) s_count++;
}

int level_filter_ready(void) { return s_count == WINDOW; }

uint16_t level_filter_median(void) {
    uint16_t tmp[WINDOW];
    unsigned n = s_count;
    if (n == 0) return 0;
    for (unsigned i = 0; i < n; i++) tmp[i] = s_win[i];
    for (unsigned i = 1; i < n; i++) {          /* insertion sort, n=5 */
        uint16_t k = tmp[i];
        unsigned j = i;
        while (j > 0 && tmp[j - 1] > k) { tmp[j] = tmp[j - 1]; j--; }
        tmp[j] = k;
    }
    return tmp[n / 2];
}