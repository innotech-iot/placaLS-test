#include <WiFi.h>
#include <atomic>

#include "wifi.hpp"
#include "mqtt.h"
#include "factory_conf.h"
#include "macros/macros.h"
#include "led.h"
#include "dosing.h"

static void wifi_task(void *params);
static SemaphoreHandle_t wifi_lock = NULL;
static std::atomic<bool> config_mode(false);

void wifi_init(){
    wifi_lock = xSemaphoreCreateMutex();

    if(!wifi_lock){
        printf("[Wi-Fi]> Mutex allocation failed\n");
        return;
    }

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    esp_err_t err = dosing_init();

    if(err){
        printf("[DOSING]> Init error: %s\n", esp_err_to_name(err));
    }

    xTaskCreate(wifi_task, "wifi", 4096, &factory_file.conf, 1, NULL);
}

bool wifi_config_lock(){
    config_mode.store(true);
    return wifi_lock && xSemaphoreTake(wifi_lock, pdMS_TO_TICKS(20000)) == pdTRUE;
}

void wifi_config_stop_reconnect(){
    config_mode.store(true);
}

static bool connect_best_registered_network(factory_conf_t *conf){
    int16_t scan_count = WiFi.scanNetworks();

    if(config_mode.load() || scan_count <= 0){
        WiFi.scanDelete();
        return false;
    }

    int best_rssi = -127;
    int best_network = -1;

    uint8_t best_bssid[6] = { 0 };
    int32_t best_channel = 0;

    wifi_data_t *networks[] = {
        &conf->wifi.network_1,
        &conf->wifi.network_2,
        &conf->wifi.network_3,
        &conf->wifi.network_4
    };

    for(int i = 0; i < scan_count; i++){
        String scanned_ssid = WiFi.SSID(i);
        int rssi = WiFi.RSSI(i);

        for(int n = 0; n < 4; n++){
            if(!GET_IF_NET_X_IS_USED(conf->wifi.net_useds, n)){
                continue;
            }

            if(scanned_ssid == networks[n]->ssid){
                if(rssi > best_rssi){
                    best_rssi = rssi;
                    best_network = n;

                    const uint8_t *bssid = WiFi.BSSID(i);
                    memcpy(best_bssid, bssid, sizeof(best_bssid));
                    best_channel = WiFi.channel(i);
                }

                break;
            }
        }
    }

    if(best_network < 0){
        WiFi.scanDelete();
        return false;
    }

    wifi_data_t *selected = networks[best_network];

    WiFi.disconnect(false);
    printf("trying to connect on Wi-Fi...\n");
    delay(100);

    set_led_state(LED_WIFI_CONNECTING_STATE);

    WiFi.begin(
        selected->ssid,
        selected->pswd,
        best_channel,
        best_bssid
    );

    WiFi.scanDelete();
    return true;
}

const char* wifi_generate_device_id(){
    static char device_id[64];

    uint8_t mac[6];
    WiFi.macAddress(mac);

    snprintf(
        device_id,
        sizeof(device_id),
        "laundryctrl-%02X%02X%02X%02X%02X%02X",
        mac[0], mac[1], mac[2],
        mac[3], mac[4], mac[5]
    );

    return device_id;
}

static void connect_to_broker(factory_conf_t *conf){
    mqtt_conn_t conn = { 0 };
    char uri[256] = { 0 };

    sprintf(
        uri, "%s://%s:%d", 
        conf->broker.has_tls ? "mqtts" : "mqtt",
        conf->broker.hostname, 
        conf->broker.port
    );

    conn.uri = uri;
    conn.client_id = wifi_generate_device_id();
    
    if(conf->broker.has_tls){
        conn.ca_path   = "/lfs/broker/ca.pem";
        conn.cert_path = "/lfs/broker/certificate.pem";
        conn.pkey_path = "/lfs/broker/private.key";
    }

    printf("mqtt err: %d\n\n", (int)mqtt_connection(&conn));
}

static void wifi_task(void *params){
    factory_conf_t *conf = (factory_conf_t*)params;

    __loop__ {
        if(config_mode.load()){
            __delay__(100);
            continue;
        }

        if(xSemaphoreTake(wifi_lock, pdMS_TO_TICKS(100)) != pdTRUE){
            __delay__(100);
            continue;
        }

        if(!config_mode.load() && WiFi.status() != WL_CONNECTED){
            connect_best_registered_network(conf);
            uint32_t start = millis();

            while(!config_mode.load() && WiFi.status() != WL_CONNECTED && millis() - start < 10000){
                __delay__(100);
            }

            if(WiFi.status() != WL_CONNECTED){
                WiFi.disconnect(false);
            }

            else if(!config_mode.load()){
                /** MQTT connection create */
                connect_to_broker(conf);
                set_led_state(LED_NORMAL_STATE);
            }
        }

        xSemaphoreGive(wifi_lock);
        __delay__(1000);
    }
}
