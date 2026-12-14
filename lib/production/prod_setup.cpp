#include "prod_setup.hpp"
#include "mqtt_services.h"
#include "sct013.h"

void invalid_state_mode();

void prod_setup(){
    __rstmem__(&factory_file, sizeof(factory_file));

    if(!factory_file_load()){
        invalid_state_mode();
    }

    if(!sct013_start(&factory_file.conf.machines.washing.current_conf, &factory_file.conf.machines.dryer.current_conf)){
        printf("[SCT013]> Current monitor initialization failed\n");
        invalid_state_mode();
    }

    mqtt_services_init();
    machines_run();
    wifi_init();
}
