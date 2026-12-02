#include "fac_setup.hpp"
#include "wifi.hpp"
#include "macros/macros.h"

#include <Arduino.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>

void http_server_init();
void http_server_loop();

bool broker_configured = false;
WebServer server(80);

void fac_run_stage_0_setup(){
    printf("factory stage 0\n\n");
    WiFi.mode(WIFI_MODE_AP);

    IPAddress ip(192, 168, 4, 1);
    IPAddress gateway(192, 168, 4, 1);
    IPAddress subnet(255, 255, 255, 0);

    WiFi.softAPConfig(ip, gateway, subnet);
    WiFi.softAP("laundryctrl-14C19F4429B4" /* wifi_generate_device_id() */);

    if(MDNS.begin("laundryctrl-14C19F4429B4")){
        printf("mDNS started: http://laundryctrl-14C19F4429B4.local\n");
    }

    else {
        printf("mDNS failed\n");
    }

    printf("AP IP: %s\n\n", WiFi.softAPIP().toString().c_str());
    http_server_init();
}

void fac_run_stage_0_loop(){
    http_server_loop();
    __delay__(50);
}

static void send_result(bool success){
    JsonDocument doc;
    doc["result"] = success ? 1 : 0;

    String response;
    serializeJson(doc, response);

    server.send(success ? 200 : 400, "application/json", response);
}

static void handle_wifi_networks(){
    printf("wifi networks\n");

    if(!server.hasArg("plain")){
        printf("wn - 1\n");
        send_result(false);
        return;
    }

    JsonDocument doc;

    if(deserializeJson(doc, server.arg("plain"))){
        printf("wn - 2\n");
        send_result(false);
        return;
    }

    if(!doc["net"].is<int>() || !doc["ssid"].is<const char*>() || !doc["pswd"].is<const char*>()){
        printf("wn - 3\n");
        send_result(false);
        return;
    }

    const int net = doc["net"];

    if(net < 1 || net > MAX_WIFI_NETWORKS){
        printf("wn - 4\n");
        send_result(false);
        return;
    }

    const char *ssid = doc["ssid"];
    const char *pswd = doc["pswd"];

    wifi_data_t *all_nets[] = {
        &factory_file.conf.wifi.network_1,
        &factory_file.conf.wifi.network_2,
        &factory_file.conf.wifi.network_3,
        &factory_file.conf.wifi.network_4
    };

    wifi_data_t *wdata = all_nets[net - 1];

    if((strlen(ssid) >= sizeof(wdata->ssid) - 1) || (strlen(pswd) >= sizeof(wdata->pswd) - 1)){
        printf("wn - 5\n");
        send_result(false);
        return;
    }

    __atrstr__(wdata->ssid, =, ssid);
    __atrstr__(wdata->pswd, =, pswd);

    uint8_t net_mask = (1U << (net - 1));

    if(wdata->ssid[0] != '\0'){
        printf("ssid: %s | pswd: %s\n", ssid, pswd);
        factory_file.conf.wifi.net_useds |= net_mask;
    }

    else {
        factory_file.conf.wifi.net_useds &= ~net_mask;
    }

    printf("wn - ok\n");
    send_result(true);
}

static void handle_broker(){
    printf("broker\n");

    if(!server.hasArg("plain")){
        printf("b - 1\n");
        send_result(false);
        return;
    }

    JsonDocument doc;

    if(deserializeJson(doc, server.arg("plain"))){
        printf("b - 2\n");
        send_result(false);
        return;
    }

    if(!doc["host"].is<const char*>() || !doc["port"].is<uint16_t>() || !doc["tls"].is<int>()){
        printf("b - 3\n");
        send_result(false);
        return;
    }

    const char *host = doc["host"];
    const uint16_t port = doc["port"];
    const int tls = doc["tls"];

    if(tls != 0 && tls != 1){
        printf("b - 4\n");
        send_result(false);
        return;
    }

    if(!strlen(host) || (strlen(host) >= sizeof(factory_file.conf.broker.hostname) - 1)){
        printf("b - 5\n");
        send_result(false);
        return;
    }

    __atrstr__(factory_file.conf.broker.hostname, =, host);
    factory_file.conf.broker.port = port;
    factory_file.conf.broker.has_tls = tls;

    broker_configured = true;
    printf("b - ok\n");
    send_result(true);
}

static void handle_wifi_confirm(){
    printf("wifi confirm\n");

    if(factory_file.conf.wifi.net_useds == 0){
        printf("wc - 1\n");
        send_result(false);
        return;
    }

    if(!broker_configured){
        printf("wc - 2\n");
        send_result(false);
        return;
    }

    factory_file.stage = FACTORY_STAGE_1;
    bool saved = factory_file_save();

    if(!saved){
        factory_file.stage = FACTORY_STAGE_0;

        printf("wc - 3\n");
        send_result(false);
        return;
    }

    printf("wc - ok\n");
    send_result(true);

    delay(100);
    ESP.restart();
}

void http_server_init(){
    server.on(
        "/conf/wifi/networks",
        HTTP_POST,
        handle_wifi_networks
    );

    server.on(
        "/conf/broker",
        HTTP_POST,
        handle_broker
    );

    server.on(
        "/conf/wifi/confirm",
        HTTP_POST,
        handle_wifi_confirm
    );

    server.onNotFound([](){
        send_result(false);
    });

    server.begin();
    printf("HTTP server started\n");
}

void http_server_loop(){
    server.handleClient();
}
