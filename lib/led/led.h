#ifndef __libled_led_h__
#define __libled_led_h__

typedef enum {
    LED_NORMAL_STATE,
    LED_FACTORY_STATE,
    LED_BOOT_STATE,
    LED_WIFI_CONNECTING_STATE,
    LED_ERROR_STATE,
    LED_CONFIG_STATE,
    LED_UPDATING_STATE
} led_state_t;

#ifdef __cplusplus
extern "C" {
#endif

void led_init();
void set_led_state(led_state_t new_state);

#ifdef __cplusplus
}
#endif

#endif // __libled_led_h__
