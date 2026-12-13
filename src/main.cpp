#include "fw_run.h"

#if FIRMWARE_RUN == PROD_FW
#include "prod_setup.hpp"
#else
#include "fac_setup.hpp"
#endif

#include "IOs.h"
#include "LittleFS.h"

#include "led.h"
#include "clock.h"
#include "config_portal.h"

void invalid_state_mode();

void setup(){
    /** 1. Initialize GPIOs/MCP23017 */
    IOs_start();

    if(!clock_init()){
        printf("fail to init clock\n\n");
    }

    /** 2. Initialize littlefs. If fail: blink led (Toggle state in 3s) */
    if(!LittleFS.begin(true, "/lfs", 10, "littlefs")){
        invalid_state_mode();
    }

    led_init();

#if FIRMWARE_RUN == PROD_FW
    prod_setup();

    if(config_portal_init() != ESP_OK){
        printf("[CONFIG]> Portal initialization failed\n");
    }
#else
    fac_setup();
#endif
}

void loop(){
#if FIRMWARE_RUN == FAC_FW
    fac_loop();
#else
    vTaskDelete(NULL);
#endif
}

void invalid_state_mode(){
    __loop__ {
        OUT_activate(LED_FEEDBACK);
        __delay__(3000);
        OUT_deactivate(LED_FEEDBACK);
        __delay__(3000);
    }
}

/*

/home/ton618/.platformio/packages/tool-esptool/esptool \
    --chip esp32s3 \
    --baud 460800 \
    write-flash \
    0x0000 .pio/build/esp32-s3-devkitc-1/bootloader.bin \
    0x8000 .pio/build/esp32-s3-devkitc-1/partitions.bin \
    0x80000 .pio/build/esp32-s3-devkitc-1/firmware.bin


curl -X POST http://192.168.4.1/conf/wifi/networks \
  -H "Content-Type: application/json" \
  -d '{"net":1,"ssid":"EtaDaSa_2.4","pswd":"etasamdani"}'

curl -X POST http://192.168.4.1/conf/broker \
  -H "Content-Type: application/json" \
  -d '{"host":"192.168.0.9","port":1883,"tls":0}'


curl -X POST http://192.168.4.1/conf/wifi/confirm

laundryctrl-14C19F4429B4/config/pumps/timers
subscribe in topic: laundryctrl-14C19F4429B4/config/current
subscribe in topic: laundryctrl-14C19F4429B4/config/confirm
subscribe in topic: laundryctrl-14C19F4429B4/broker/res/ca
subscribe in topic: laundryctrl-14C19F4429B4/broker/res/certificate
subscribe in topic: laundryctrl-14C19F4429B4/broker/res/key

*/
