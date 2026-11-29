#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>

#include "IOs.h"
#include "LittleFS.h"
#include "wifi.hpp"
#include "factory_conf.h"
#include "macros/macros.h"

void invalid_state_mode();

void setup(){
    /** 1. Initialize GPIOs/MCP23017 */
    IOs_start();

    /** 2. Initialize littlefs. If fail: blink led (Toggle state in 3s) */
    if(!LittleFS.begin(true, "/lfs", 10, "littlefs")){
        invalid_state_mode();
    }

    __rstmem__(&factory_file, sizeof(factory_file));
    factory_file.conf.broker.has_tls = false;
    factory_file.conf.broker.port = 1883;
    __atrstr__(factory_file.conf.broker.hostname, =, "192.168.0.9");

    factory_file.conf.wifi.net_useds = USE_NET_1;
    __atrstr__(factory_file.conf.wifi.network_1.ssid, =, "EtaDaSa_2.4");
    __atrstr__(factory_file.conf.wifi.network_1.pswd, =, "etasamdani");

    wifi_init();
}

void loop(){
    __delay__(100);
}

void invalid_state_mode(){
    __loop__ {
        OUT_activate(LED_ENERGY);
        __delay__(3000);
        OUT_deactivate(LED_ENERGY);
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

*/
