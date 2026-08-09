/* Host port + the world the firmware thinks it lives in.
 *
 * Nothing here is visible to app/. The firmware asks for an echo distance and
 * gets a number; it cannot tell whether a ToF module or this file produced it.
 * That is the point: the logic under test is the logic that would ship. */
#include "hal_time.h"
#include "hal_log.h"
#include "hal_sensor.h"
#include "hal_modem.h"
#include "hal_power.h"
#include "hal_downlink.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
  #include <windows.h>
  #include <conio.h>
#else
  #include <unistd.h>
  #include <sys/select.h>
#endif

#define TANK_MM         1200
#define BATTERY_UAH     (19000ull * 1000ull)   /* 2x D-cell LiSOCl2, 19 Ah */
#define CHUNK_S         900u                   /* world resolution: 15 min */
#define FILL_MM_PER_DAY 60                     /* kitchen adds oil after service */
#define PICKUP_PERIOD_S (6u * 86400u)          /* collector runs a weekly route */

/* ---------------- world state ---------------- */
static uint64_t s_vms         = 0;
static int32_t  s_true_mm     = 340;
static int32_t  s_fill_acc    = 0;    /* mm-seconds; keeps the fractional part */
static int32_t  s_drain_acc   = 0;
static int16_t  s_temp_c10    = -180;
static int      s_net_up      = 1;
static uint32_t s_outage_end  = 0;
static uint64_t s_used_uah    = 0;
static int      s_motion      = 0;
static uint32_t s_rate_mm_h   = 0;    /* active drain */
static uint32_t s_drain_end   = 0;
static uint32_t s_next_pickup = PICKUP_PERIOD_S;
static uint32_t s_speed       = 3600; /* virtual seconds per real second */
static unsigned s_seed        = 1337;
static char     s_pending[32];
static int      s_have_pending = 0;

/* LiSOCl2 leaks ~1%/year whatever the firmware does. Computed from total
 * elapsed time rather than accumulated per step, so it can neither drift nor
 * truncate to zero on a short interval. At this duty cycle it dominates
 * everything the firmware spends, which is exactly why it must be modelled. */
static uint64_t total_uah(void) {
    uint64_t self = (BATTERY_UAH / 100ull) * (s_vms / 1000ull) / 31557600ull;
    return s_used_uah + self;
}

static void sim_sleep_us(unsigned long us) {
#ifdef _WIN32
    Sleep((DWORD)(us / 1000ul));
#else
    usleep((useconds_t)us);
#endif
}

static int rnd(int span) {                 /* deterministic, seeded */
    s_seed = s_seed * 1103515245u + 12345u;
    return (int)((s_seed >> 16) % (unsigned)(2 * span + 1)) - span;
}

static void emit_world(void) {
    printf("WORLD t=%llu true=%d temp=%d net=%d uah=%llu speed=%u\n",
           (unsigned long long)(s_vms / 1000), s_true_mm, s_temp_c10,
           s_net_up, (unsigned long long)total_uah(), s_speed);
    fflush(stdout);
}

/* Non-blocking read of one command line from stdin. */
static int read_line(char *out, size_t n) {
#ifdef _WIN32
    static char acc[64];
    static size_t len = 0;
    while (_kbhit()) {
        int c = _getch();
        if (c == '\r' || c == '\n') {
            acc[len] = '\0';
            if (len == 0) continue;
            strncpy(out, acc, n - 1); out[n - 1] = '\0';
            len = 0;
            return 1;
        } else if (len < sizeof acc - 1) {
            acc[len++] = (char)c;
        }
    }
    return 0;
#else
    fd_set fds; struct timeval tv = {0, 0};
    FD_ZERO(&fds); FD_SET(0, &fds);
    if (select(1, &fds, NULL, NULL, &tv) <= 0) return 0;
    if (!fgets(out, (int)n, stdin)) return 0;
    return 1;
#endif
}

static void poll_input(void) {
    char line[64];
    if (!read_line(line, sizeof line)) return;
    uint32_t now = (uint32_t)(s_vms / 1000);

    if (!strncmp(line, "THEFT", 5)) {
        s_rate_mm_h = 1800; s_drain_end = now + 900; s_motion = 1;
        printf("EVT %u WORLD THEFT_INJECTED\n", now);
    } else if (!strncmp(line, "PICKUP", 6)) {
        s_rate_mm_h = 1400; s_drain_end = now + 900;
        printf("EVT %u WORLD PICKUP_INJECTED\n", now);
    } else if (!strncmp(line, "OUTAGE", 6)) {
        int h = atoi(line + 6); if (h <= 0) h = 72;
        s_net_up = 0; s_outage_end = now + (uint32_t)h * 3600u;
        printf("EVT %u WORLD OUTAGE_%dh\n", now, h);
    } else if (!strncmp(line, "TEMP", 4)) {
        s_temp_c10 = (int16_t)(atoi(line + 4) * 10);
        printf("EVT %u WORLD TEMP_SET\n", now);
    } else if (!strncmp(line, "SPEED", 5)) {
        int v = atoi(line + 5); if (v > 0) s_speed = (uint32_t)v;
    } else if (!strncmp(line, "UPLINK", 6)) {
        strcpy(s_pending, "U"); s_have_pending = 1;
    }
    fflush(stdout);
}

static void advance(uint32_t seconds) {
    uint32_t now = (uint32_t)(s_vms / 1000);

    if (s_rate_mm_h && now < s_drain_end) {
        /* Accumulate mm-seconds rather than truncating each step to zero. */
        s_drain_acc += (int32_t)(s_rate_mm_h * seconds);
        while (s_drain_acc >= 3600) { s_true_mm -= 1; s_drain_acc -= 3600; }
        if (s_true_mm < 0) s_true_mm = 0;
    } else {
        s_rate_mm_h = 0;
        s_drain_acc = 0;
        s_fill_acc += FILL_MM_PER_DAY * (int32_t)seconds;
        while (s_fill_acc >= 86400) { s_true_mm += 1; s_fill_acc -= 86400; }
        if (s_true_mm > TANK_MM) s_true_mm = TANK_MM;

        /* The collector runs a route. Without this the tank fills to the brim
         * and stays there, which is not a world worth testing against. */
        if (now >= s_next_pickup) {
            s_rate_mm_h    = 1400;
            s_drain_end    = now + 900u;
            s_next_pickup  = now + PICKUP_PERIOD_S + (uint32_t)(rnd(1) * 86400);
            printf("EVT %u WORLD SCHEDULED_PICKUP\n", now);
            fflush(stdout);
        }
    }

    if (!s_net_up && now >= s_outage_end) s_net_up = 1;
    s_vms += (uint64_t)seconds * 1000u;
}

/* ---------------- HAL: time ---------------- */
uint64_t hal_time_ms(void) { return s_vms; }

void hal_time_sleep_ms(uint32_t ms) {
    uint32_t remaining = ms / 1000u;
    while (remaining > 0) {
        uint32_t step = (remaining > CHUNK_S) ? CHUNK_S : remaining;
        advance(step);
        remaining -= step;
        poll_input();
        emit_world();
        sim_sleep_us((unsigned long)(1000000.0 * (double)step / (double)s_speed));
    }
}

/* ---------------- HAL: log ---------------- */
void hal_log_putc(char c) { fputc(c, stdout); if (c == '\n') fflush(stdout); }
void hal_log_puts(const char *s) { fputs(s, stdout); fflush(stdout); }

/* ---------------- HAL: sensor ---------------- */
uint16_t hal_sensor_read_echo_mm(void) {
    int32_t true_dist = TANK_MM - s_true_mm;
    /* The module reports assuming 20 C. Colder air is slower, so it reads long. */
    int32_t c_x10 = 3313 + (606 * (int32_t)s_temp_c10) / 1000;
    int32_t echo  = (true_dist * 3434) / (c_x10 ? c_x10 : 3434);
    echo += rnd(4);                                  /* ranging noise */
    if (rnd(100) > 92) echo -= 30 + rnd(20);         /* foam: early echo */
    if (echo < 0) echo = 0;
    if (echo > TANK_MM) echo = TANK_MM;
    return (uint16_t)echo;
}

int16_t hal_sensor_read_temp_c10(void) { return s_temp_c10; }

int hal_sensor_motion_latched(void) { int m = s_motion; s_motion = 0; return m; }

/* ---------------- HAL: modem ---------------- */
modem_result_t hal_modem_attach(void) {
    return s_net_up ? MODEM_OK : MODEM_ERR_NO_COVERAGE;
}

modem_result_t hal_modem_send(const uint8_t *buf, unsigned len) {
    if (!s_net_up) return MODEM_ERR_NO_COVERAGE;
    printf("TLM ");
    for (unsigned i = 0; i < len; i++) printf("%02X", buf[i]);
    printf("\n"); fflush(stdout);
    return MODEM_OK;
}

void hal_modem_detach(void) { }

int hal_modem_rssi_dbm(void) { return s_net_up ? (-75 + rnd(12)) : -113; }

modem_result_t hal_modem_request_psm(uint32_t tau_s, uint32_t active_s) {
    (void)tau_s; (void)active_s;
    return s_net_up ? MODEM_OK : MODEM_ERR_NO_COVERAGE;
}

uint32_t hal_modem_granted_tau_s(void) { return 3600; }

/* ---------------- HAL: power ---------------- */
void hal_power_draw(uint32_t microamps, uint32_t ms) {
    s_used_uah += ((uint64_t)microamps * (uint64_t)ms) / 3600000ull;
}

uint32_t hal_power_used_uah(void) {
    uint64_t t = total_uah();
    return (uint32_t)(t > 0xFFFFFFFFull ? 0xFFFFFFFFull : t);
}

/* ---------------- HAL: downlink ---------------- */
int hal_downlink_poll(char *buf, unsigned buflen) {
    poll_input();
    if (!s_have_pending) return 0;
    strncpy(buf, s_pending, buflen - 1);
    buf[buflen - 1] = '\0';
    s_have_pending = 0;
    return 1;
}