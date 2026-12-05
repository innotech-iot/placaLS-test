#include "fac_setup.hpp"
#include "wifi.hpp"
#include "mqtt.h"
#include "macros/macros.h"

#include <Arduino.h>
#include <WebServer.h>
#include <ArduinoJson.h>

#define TIMEOUT_TO_REQ_BROKER_FILE (60 * 1000)

bool ca_recv = false;
bool cert_recv = false;
bool key_recv = false;

bool last_ca_recv = false;
bool last_cert_recv = false;

uint32_t timer_to_req_file = 0;

void fac_run_stage_2_setup(){
    wifi_init();
}

void fac_run_stage_2_loop(){
    printf("running stage 2\n");

    if(!ca_recv){
        if(!timer_to_req_file || (millis() - timer_to_req_file >= TIMEOUT_TO_REQ_BROKER_FILE)){
            mqtt_publish("{'request': 1}", MQTT_BROKER_REQ_CA_TOPIC);
            timer_to_req_file = millis();
        }

        __delay__(3000);
        return;
    }

    if(!last_ca_recv){
        last_ca_recv = true;
        timer_to_req_file = 0;
    }

    if(!cert_recv){
        if(!timer_to_req_file || (millis() - timer_to_req_file >= TIMEOUT_TO_REQ_BROKER_FILE)){
            mqtt_publish("{'request': 1}", MQTT_BROKER_REQ_CERTIFICATE_TOPIC);
            timer_to_req_file = millis();
        }

        __delay__(3000);
        return;
    }

    if(!last_cert_recv){
        last_cert_recv = true;
        timer_to_req_file = 0;
    }

    if(!key_recv){
        if(!timer_to_req_file || (millis() - timer_to_req_file >= TIMEOUT_TO_REQ_BROKER_FILE)){
            mqtt_publish("{'request': 1}", MQTT_BROKER_REQ_KEY_TOPIC);
            timer_to_req_file = millis();
        }

        __delay__(3000);
        return;
    }

    factory_file.stage = FACTORY_STAGE_3;

    if(!factory_file_save()){
        factory_file.stage = FACTORY_STAGE_2;
        mqtt_publish("{'register': 0}", MQTT_BROKER_REGISTER_RES_TOPIC);
    }

    else {
        mqtt_publish("{'register': 1}", MQTT_BROKER_REGISTER_RES_TOPIC);
    }

    mqtt_publish("{}", MQTT_TIMESTAMP_REQ_TOPIC);
    __delay__(200);
    mqtt_publish("{}", MQTT_TIMESTAMP_REQ_TOPIC);
    __delay__(200);

    __delay__(200);
    ESP.restart();
}
