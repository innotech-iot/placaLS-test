#ifndef __libdosing_dosing_h__
#define __libdosing_dosing_h__

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define DOSING_MAC_SZ 6
#define DOSING_REPORT_INTERVAL_MS 10000
#define DOSING_REPORT_TIMEOUT_MS 30000

typedef enum {
    DOSING_STATUS_IDLE,
    DOSING_STATUS_OPERATING,
    DOSING_STATUS_SECURY
} dosing_status_t;

typedef enum {
    DOSING_MODE_SLAVE,
    DOSING_MODE_MANUAL,
    DOSING_MODE_CONF,
    DOSING_MODE_SECURY
} dosing_mode_t;

/* Keep the native ESP32 layout identical to ldry_dosing sys_report_t. */
typedef struct {
    struct {
        struct {
            float i;
            uint8_t opx[4];
            uint8_t alert_n;
        } input;

        struct {
            uint8_t pumps[4];
            uint8_t pumps_cut;
            uint8_t fail_rst;
            uint8_t valve;
        } output;
    } io;

    uint8_t s_mac[DOSING_MAC_SZ];
    dosing_status_t status;
    dosing_mode_t mode;
} dosing_report_t;

typedef struct {
    uint8_t mac[DOSING_MAC_SZ];
    bool paired;
    bool online;
    bool report_valid;
    int64_t last_report_ms;
    dosing_report_t report;
} dosing_state_t;

#ifdef __cplusplus
extern "C" {
#endif

/* LittleFS must be mounted and Wi-Fi STA started. */
esp_err_t dosing_init(void);
bool dosing_get_state(dosing_state_t *state);
void dosing_pause(void);

#ifdef __cplusplus
}
#endif

#endif
