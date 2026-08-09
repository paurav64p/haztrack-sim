#include "app.h"
#include "level.h"
#include "theft.h"
#include "telemetry.h"
#include "hal_time.h"
#include "hal_log.h"
#include "hal_sensor.h"
#include "hal_modem.h"
#include "hal_power.h"
#include "hal_downlink.h"
#include <string.h>

/* ---- Power table. Values from datasheets; cited so they can be argued with.
 * STM32L432 STOP2 + LIS2DH12 low-power + modem PSM floor. -------------------*/
#define UA_SLEEP          3u        /* STOP2 + accel LP + modem PSM          */
#define UA_MCU_ACTIVE  6000u        /* 80 MHz run                            */
#define UA_TOF        25000u        /* ranging burst                         */
#define UA_MODEM_ATT  60000u        /* attach / registration search          */
#define UA_MODEM_TX  250000u        /* LTE-M TX peak, averaged over burst    */

#define MS_TOF_BURST     300u
#define MS_ATTACH       8000u
#define MS_TX            500u

#define MEASURE_INTERVAL_S    (6u * 3600u)
#define MEASURES_PER_UPLINK   4
#define QUEUE_CAP             64      /* R5: 72 h dark at 6 h cadence = 12   */
#define SAMPLES_PER_MEASURE   5

static app_state_t  s_state = ST_BOOT;
static theft_ctx_t  s_theft;
static unsigned     s_since_uplink = 0;
static uint32_t     s_uptime_s = 0;
static uint8_t      s_flags = 0;
static uint16_t     s_level_mm = 0;
static int16_t      s_temp_c10 = 0;
static uint8_t      s_queue[QUEUE_CAP][TLM_PACKET_BYTES];
static unsigned     s_qhead = 0, s_qcount = 0;
static unsigned     s_backoff_s = 60;

static const char *k_state_names[ST_COUNT] = {
    "BOOT","SELFTEST","IDLE_SLEEP","MEASURE","EVALUATE","UPLINK","FAULT_BACKOFF"
};
static const char *k_reason_names[RC_COUNT] = {
    "NONE","POWER_ON","SELFTEST_PASS","WAKE_TIMER","MEASURE_OK",
    "NO_UPLINK_DUE","UPLINK_DUE","UPLINK_OK","THEFT_SUSPECTED",
    "NO_COVERAGE","QUEUE_DRAINED","FORCED"
};

const char *app_state_name(app_state_t s)  { return (s < ST_COUNT)  ? k_state_names[s]  : "?"; }
const char *app_reason_name(app_reason_t r){ return (r < RC_COUNT) ? k_reason_names[r] : "?"; }

static void log_u32(uint32_t v) {
    char buf[12]; int i = 11; buf[11] = '\0';
    if (!v) { hal_log_putc('0'); return; }
    while (v && i > 0) { buf[--i] = (char)('0' + (v % 10)); v /= 10; }
    hal_log_puts(&buf[i]);
}

static void transition(app_state_t next, app_reason_t reason) {
    hal_log_puts("EVT ");
    log_u32(s_uptime_s);
    hal_log_putc(' ');
    hal_log_puts(app_state_name(s_state));
    hal_log_puts("->");
    hal_log_puts(app_state_name(next));
    hal_log_putc(' ');
    hal_log_puts(app_reason_name(reason));
    hal_log_putc('\n');
    s_state = next;
}

static void queue_push(const uint8_t *pkt) {
    if (s_qcount == QUEUE_CAP) {          /* full: drop oldest, never newest */
        s_qhead = (s_qhead + 1) % QUEUE_CAP;
        s_qcount--;
    }
    unsigned tail = (s_qhead + s_qcount) % QUEUE_CAP;
    memcpy(s_queue[tail], pkt, TLM_PACKET_BYTES);
    s_qcount++;
    s_flags = (uint8_t)(s_qcount > 1 ? (s_flags | TLM_FLAG_BACKLOG)
                                     : (s_flags & (uint8_t)~TLM_FLAG_BACKLOG));
}

static void sleep_s(uint32_t s) {
    hal_power_draw(UA_SLEEP, s * 1000u);
    hal_time_sleep_ms(s * 1000u);
    s_uptime_s += s;
}

static int in_service_window(uint32_t uptime_s) {
    uint32_t hour = (uptime_s / 3600u) % 24u;
    return (hour >= 8u && hour < 17u);      /* collectors run business hours */
}

void app_init(void) {
    s_state = ST_BOOT;
    s_since_uplink = 0; s_uptime_s = 0; s_flags = 0;
    s_qhead = 0; s_qcount = 0; s_backoff_s = 60;
    level_filter_reset();
    theft_init(&s_theft);
    hal_log_puts("EVT 0 - BOOT HT-100 v0.2.0-dev\n");
    transition(ST_SELFTEST, RC_POWER_ON);
}

void app_step(void) {
    char cmd[32];
    if (hal_downlink_poll(cmd, sizeof cmd)) {
        if (cmd[0] == 'U') {                  /* forced uplink from backend */
            transition(ST_UPLINK, RC_FORCED);
            return;
        }
    }

    switch (s_state) {
    case ST_SELFTEST:
        hal_power_draw(UA_MCU_ACTIVE, 200);
        transition(ST_IDLE_SLEEP, RC_SELFTEST_PASS);
        break;

    case ST_IDLE_SLEEP:
        sleep_s(MEASURE_INTERVAL_S);
        transition(ST_MEASURE, RC_WAKE_TIMER);
        break;

    case ST_MEASURE: {
        s_temp_c10 = hal_sensor_read_temp_c10();
        level_filter_reset();
        for (unsigned i = 0; i < SAMPLES_PER_MEASURE; i++) {
            hal_power_draw(UA_TOF, MS_TOF_BURST);
            uint16_t echo = hal_sensor_read_echo_mm();
            level_filter_push(level_compensate(echo, s_temp_c10));
        }
        hal_power_draw(UA_MCU_ACTIVE, 50);
        s_level_mm = level_filter_median();
        s_since_uplink++;
        transition(ST_EVALUATE, RC_MEASURE_OK);
        break;
    }

    case ST_EVALUATE: {
        int motion = hal_sensor_motion_latched();
        int theft  = theft_evaluate(&s_theft, s_level_mm, s_uptime_s,
                                    motion, in_service_window(s_uptime_s));

        tlm_record_t rec;
        rec.uptime_s     = s_uptime_s;
        rec.level_mm     = s_level_mm;
        rec.temp_c10     = s_temp_c10;
        rec.used_mah     = (uint16_t)(hal_power_used_uah() / 1000u);
        rec.rssi_neg_dbm = (uint8_t)(-hal_modem_rssi_dbm());
        rec.queue_depth  = (uint8_t)s_qcount;
        rec.flags        = theft ? (uint8_t)(s_flags | TLM_FLAG_THEFT) : s_flags;

        uint8_t pkt[TLM_PACKET_BYTES];
        tlm_pack(&rec, pkt, sizeof pkt);
        queue_push(pkt);

        if (theft) {
            /* R4: 15 min budget. Uplink now, do not wait for the daily batch. */
            transition(ST_UPLINK, RC_THEFT_SUSPECTED);
        } else if (s_since_uplink >= MEASURES_PER_UPLINK) {
            transition(ST_UPLINK, RC_UPLINK_DUE);
        } else {
            transition(ST_IDLE_SLEEP, RC_NO_UPLINK_DUE);
        }
        break;
    }

    case ST_UPLINK: {
        hal_power_draw(UA_MODEM_ATT, MS_ATTACH);
        if (hal_modem_attach() != MODEM_OK) {
            hal_modem_detach();
            transition(ST_FAULT_BACKOFF, RC_NO_COVERAGE);
            break;
        }
        /* Oldest-first so the backend sees a coherent timeline (R5). */
        while (s_qcount > 0) {
            hal_power_draw(UA_MODEM_TX, MS_TX);
            if (hal_modem_send(s_queue[s_qhead], TLM_PACKET_BYTES) != MODEM_OK) break;
            s_qhead = (s_qhead + 1) % QUEUE_CAP;
            s_qcount--;
        }
        hal_modem_detach();
        if (s_qcount == 0) {
            s_flags = (uint8_t)(s_flags & (uint8_t)~(TLM_FLAG_BACKLOG | TLM_FLAG_THEFT));
            s_since_uplink = 0;
            s_backoff_s = 60;
            transition(ST_IDLE_SLEEP, RC_QUEUE_DRAINED);
        } else {
            transition(ST_FAULT_BACKOFF, RC_NO_COVERAGE);
        }
        break;
    }

    case ST_FAULT_BACKOFF:
        /* Capped exponential backoff. The cap exists because 4000 devices
         * retrying in lockstep after a regional outage is a self-inflicted
         * DDoS on our own backend. Jitter belongs here too: see TODO. */
        sleep_s(s_backoff_s);
        s_backoff_s = (s_backoff_s < 3600u) ? s_backoff_s * 2u : 3600u;
        transition(ST_UPLINK, RC_WAKE_TIMER);
        break;

    case ST_BOOT:
    default:
        transition(ST_IDLE_SLEEP, RC_NONE);
        break;
    }
}

app_state_t app_get_state(void) { return s_state; }
uint32_t    app_uptime_s(void)  { return s_uptime_s; }
uint16_t    app_level_mm(void)  { return s_level_mm; }
unsigned    app_queue_depth(void) { return s_qcount; }