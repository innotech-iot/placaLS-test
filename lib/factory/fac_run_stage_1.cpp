#include "fac_setup.hpp"
#include "wifi.hpp"
#include "mqtt.h"
#include "macros/macros.h"

#include <Arduino.h>
#include <WebServer.h>
#include <ArduinoJson.h>

bool pumps_configured = false;
bool dryer_current_configured = false;
bool washing_current_configured = false;
bool dryer_insert_coin_configured = true;
bool washing_insert_coin_configured = true;

void fac_run_stage_1_setup(){
    wifi_init();
}

void fac_run_stage_1_loop(){
    printf("running stage 1\n");
    __delay__(3000);
}