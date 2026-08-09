#include "telemetry.h"

uint16_t tlm_crc16(const uint8_t *data, unsigned len) {
    uint16_t crc = 0xFFFF;
    for (unsigned i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0xA001u) : (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

static void put_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

unsigned tlm_pack(const tlm_record_t *rec, uint8_t *out, unsigned outlen) {
    if (outlen < TLM_PACKET_BYTES) return 0;

    out[0] = TLM_VERSION;
    out[1] = rec->flags;
    out[2] = (uint8_t)(rec->uptime_s & 0xFFu);
    out[3] = (uint8_t)((rec->uptime_s >> 8) & 0xFFu);
    out[4] = (uint8_t)((rec->uptime_s >> 16) & 0xFFu);
    out[5] = (uint8_t)((rec->uptime_s >> 24) & 0xFFu);
    put_u16(&out[6],  rec->level_mm);
    put_u16(&out[8],  (uint16_t)rec->temp_c10);
    put_u16(&out[10], rec->used_mah);
    out[12] = rec->rssi_neg_dbm;
    out[13] = rec->queue_depth;
    put_u16(&out[14], tlm_crc16(out, 14));
    return TLM_PACKET_BYTES;
}