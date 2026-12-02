#include "prod_setup.hpp"
#include "mqtt_services.h"

void invalid_state_mode();

void prod_setup(){
    __rstmem__(&factory_file, sizeof(factory_file));

    if(!factory_file_load()){
        invalid_state_mode();
    }

    mqtt_services_init();
    machines_run();
    wifi_init();
}
