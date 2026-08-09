#ifndef TELEMETRY_H
#define TELEMETRY_H
#include <stdint.h>

#define TLM_VERSION      1
#define TLM_PACKET_BYTES 16

#define TLM_FLAG_THEFT      (1u << 0)
#define TLM_FLAG_LOW_BATT   (1u << 1)
#define TLM_FLAG_BACKLOG    (1u << 2)
#define TLM_FLAG_SENSOR_BAD (1u << 3)

typedef struct {
    uint32_t uptime_s;
    uint16_t level_mm;      /* compensated, filtered */
    int16_t  temp_c10;
    uint16_t used_mah;
    uint8_t  rssi_neg_dbm;
    uint8_t  queue_depth;
    uint8_t  flags;
} tlm_record_t;

/* Packs to a fixed 16 bytes, little-endian, CRC16 tail. Binary rather than
 * JSON because payload is metered, but connection setup dominates the energy
 * cost, so batching buys far more than encoding does. */
unsigned tlm_pack(const tlm_record_t *rec, uint8_t *out, unsigned outlen);
uint16_t tlm_crc16(const uint8_t *data, unsigned len);

#endif