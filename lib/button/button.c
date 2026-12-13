#include "IOs.h"
#include "macros/macros.h"
#include "get_time.h"
#include "config_portal.h"

#include "freertos/FreeRTOS.h"

#define NETBTN_HOLD_EVENT_TIME 12000

static void netbtn_task(void *params){
    int64_t hold_ms = 0;

    __loop__ {
        __delay__(100);

        if(!IN_is_activated(NET_BUTTON, false)){
            if(hold_ms){
                printf("Net button released\n");
            }

            hold_ms = 0;
            continue;
        }

        if(!hold_ms){
            printf("Net button pressed\n");
            hold_ms = get_tm_ms();
            continue;
        }

        if(get_tm_ms() - hold_ms >= NETBTN_HOLD_EVENT_TIME){
            printf("Net button hold event\n");
            config_portal_open();

            while(IN_is_activated(NET_BUTTON, false)){
                __delay__(500);
            }

            hold_ms = 0;
        }
    }
}

void netbtn_init(){
    xTaskCreate(netbtn_task, "netbtn", 2048, NULL, 1, NULL);
}
