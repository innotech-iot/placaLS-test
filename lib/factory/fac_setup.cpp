#include "fac_setup.hpp"
#include "wifi.hpp"
#include "macros/macros.h"

#include "mqtt.h"
#include "mqtt_services.h"
#include <Arduino.h>
#include <WebServer.h>
#include <ArduinoJson.h>

#include "fac_run_stage_0.hpp"
#include "fac_run_stage_1.hpp"
#include "fac_run_stage_2.hpp"

void invalid_state_mode();
void fac_run_stage_setup();

void fac_setup(){
    if(!factory_file_load()){
        invalid_state_mode();
    }

    fac_run_stage_setup();
}

void fac_run_stage_setup(){
    if(factory_file.stage == FACTORY_STAGE_0){
        fac_run_stage_0_setup();
        return;
    }

    if(factory_file.stage == FACTORY_STAGE_1){
        fac_run_stage_1_setup();
        return;
    }

    if(factory_file.stage == FACTORY_STAGE_2){
        fac_run_stage_2_setup();
        return;
    }

    printf("factory stage 3\n\n");
    wifi_init();
    mqtt_services_init();
}

float percentual = 0.f;

void fac_loop(){
    printf("------RUN stage: %d\n\n", factory_file.stage);

    if(factory_file.stage == FACTORY_STAGE_0){
        fac_run_stage_0_loop();
        return;
    }

    if(factory_file.stage == FACTORY_STAGE_1){
        fac_run_stage_1_loop();
        return;
    }

    if(factory_file.stage == FACTORY_STAGE_2){
        fac_run_stage_2_loop();
        return;
    }

    if(factory_file.stage == FACTORY_STAGE_3){
        if(mqtt_is_connected()){
            char buf[128] = { 0 };

            if(percentual >= 100.f){
                sprintf(buf, "{'status': 'completed'}");
                mqtt_publish(buf, MQTT_INSTALLATION_TOPIC);
                
                factory_file.stage = FACTORY_STAGE_4;
                factory_file_save();

                __delay__(200);
                ESP.restart();
            }

            else {
                sprintf(buf, "{'status': '%.1f %%'}", percentual);
                mqtt_publish(buf, MQTT_INSTALLATION_TOPIC);
                percentual += 0.4f;
            }
        }

        __delay__(900);
        return;
    }

    printf("running stage 4\n");
    mqtt_monitor_request_status_update();
    __delay__(3000);
}
