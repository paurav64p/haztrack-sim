#ifndef HAL_MODEM_H
#define HAL_MODEM_H
#include <stdint.h>

typedef enum {
    MODEM_OK = 0,
    MODEM_ERR_NO_COVERAGE = -1,
    MODEM_ERR_DENIED      = -2,
    MODEM_ERR_TIMEOUT     = -3
} modem_result_t;

modem_result_t hal_modem_attach(void);
modem_result_t hal_modem_send(const uint8_t *buf, unsigned len);
void           hal_modem_detach(void);
int            hal_modem_rssi_dbm(void);

/* PSM: what we asked for vs what the network granted. These differ in the
 * field far more often than people expect, and the difference is measured
 * in years of battery life. */
modem_result_t hal_modem_request_psm(uint32_t tau_s, uint32_t active_s);
uint32_t       hal_modem_granted_tau_s(void);

#endif