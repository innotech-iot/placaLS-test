#include "prod_setup.hpp"

void prod_setup(){
    __rstmem__(&factory_file, sizeof(factory_file));
    factory_file.conf.broker.has_tls = false;
    factory_file.conf.broker.port = 1883;
    __atrstr__(factory_file.conf.broker.hostname, =, "192.168.0.9");

    factory_file.conf.wifi.net_useds = USE_NET_1;
    __atrstr__(factory_file.conf.wifi.network_1.ssid, =, "EtaDaSa_2.4");
    __atrstr__(factory_file.conf.wifi.network_1.pswd, =, "etasamdani");

    factory_file.conf.machines.dryer.insert_coin_conf.pulse_ms.high = 2000;
    factory_file.conf.machines.dryer.insert_coin_conf.pulse_ms.low = 2000;

    factory_file.conf.machines.washing.insert_coin_conf.pulse_ms.high = 2000;
    factory_file.conf.machines.washing.insert_coin_conf.pulse_ms.low = 2000;

    machines_run();
    wifi_init();
}