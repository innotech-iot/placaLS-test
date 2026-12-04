#include "IOs.h"
#include "fw_run.h"

typedef enum {
    LED_NORMAL_STATE,
    LED_FACTORY_STATE,
    LED_BOOT_STATE,
    LED_WIFI_CONNECTING_STATE,
    LED_UPDATING_STATE,
    LED_ERROR_STATE
} led_state_t;

#if FIRMWARE_RUN == PROD_FW
led_state_t lstate = LED_BOOT_STATE;
#else
led_state_t lstate = LED_FACTORY_STATE;
#endif