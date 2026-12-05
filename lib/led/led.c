#include "IOs.h"
#include "led.h"
#include "fw_run.h"
#include "macros/macros.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define __led_on__()  OUT_activate(LED_FEEDBACK)
#define __led_off__() OUT_deactivate(LED_FEEDBACK)

#if FIRMWARE_RUN == PROD_FW
led_state_t lstate = LED_BOOT_STATE;
#else
led_state_t lstate = LED_FACTORY_STATE;
#endif

static void led_task(void *params);

void led_init(){
    xTaskCreate(led_task, "led", 2048, NULL, 1, NULL);
}

void set_led_state(led_state_t new_state){
    if(new_state > lstate || new_state == LED_NORMAL_STATE){
        lstate = new_state;
    }    
}

static void led_task(void *params){
    uint32_t on_ms;
    uint32_t off_ms;

    __loop__ {
        switch(lstate){
            case LED_NORMAL_STATE:
                __led_on__();
                vTaskDelay(pdMS_TO_TICKS(1000));
                break;

            case LED_FACTORY_STATE:
                on_ms = 1000;
                off_ms = 100;
                goto blink;

            case LED_BOOT_STATE:
                on_ms = 500;
                off_ms = 100;
                goto blink;

            case LED_WIFI_CONNECTING_STATE:
                on_ms = 300;
                off_ms = 100;
                goto blink;

            case LED_ERROR_STATE:
                on_ms = 500;
                off_ms = 1000;
                goto blink;

            case LED_CONFIG_STATE:
                on_ms = 300;
                off_ms = 300;
                goto blink;

            case LED_UPDATING_STATE:
                on_ms = 200;
                off_ms = 200;
                goto blink;

            default:
                __led_off__();
                vTaskDelay(pdMS_TO_TICKS(100));
                break;
        }

        continue;

    blink:
        __led_on__();
        vTaskDelay(pdMS_TO_TICKS(on_ms));

        __led_off__();
        vTaskDelay(pdMS_TO_TICKS(off_ms));
    }
}
