#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <atomic>

#include "config_portal.h"
#include "config_settings.hpp"
#include "wifi.hpp"
#include "mqtt.h"
#include "machine.h"
#include "dosing.h"
#include "led.h"
#include "esp_random.h"

extern const uint8_t config_html_start[] asm("_binary_html_config_html_start");
extern const uint8_t config_html_end[] asm("_binary_html_config_html_end");

static WebServer server(IPAddress(192, 168, 4, 1), 80);
static TaskHandle_t portal_task = NULL;
static std::atomic<bool> active(false);
static bool prepared = false;
static bool wifi_locked = false;
static bool restart_requested = false;
static uint32_t restart_at = 0;
static char device_id[32] = "";
static char session_token[33] = "";

static void send_result_(int status, const char *message){
    JsonDocument json;
    json["result"] = status == 200 ? 1 : 0;
    json["message"] = message;
    String response;
    serializeJson(json, response);
    server.sendHeader("Cache-Control", "no-store");
    server.send(status, "application/json; charset=utf-8", response);
}

static bool authorized_(){
    if(restart_requested){
        send_result_(409, "A placa está reiniciando.");
        return false;
    }

    if(server.header("X-Config-Token") != session_token){
        send_result_(403, "Recarregue a página para continuar.");
        return false;
    }

    return true;
}

static void handle_get_config_(){
    JsonDocument json;
    json["id"] = device_id;
    json["token"] = session_token;
    config_settings_read(json, &factory_file.conf);
    String response;
    serializeJson(json, response);
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json; charset=utf-8", response);
}

static void handle_save_(){
    if(!authorized_()){
        return;
    }

    if(!server.hasArg("plain") || server.arg("plain").length() > 4096){
        send_result_(400, "Configuração ausente ou muito grande.");
        return;
    }

    JsonDocument json;

    if(deserializeJson(json, server.arg("plain"))){
        send_result_(400, "Não foi possível ler a configuração.");
        return;
    }

    factory_file_t candidate = factory_file;
    const char *error = config_settings_parse(json.as<JsonVariantConst>(), &factory_file.conf, &candidate.conf);

    if(error){
        send_result_(400, error);
        return;
    }

    if(!factory_file_save_copy(&candidate)){
        send_result_(500, "Falha ao salvar. As configurações anteriores foram mantidas.");
        return;
    }

    send_result_(200, "Configurações salvas. A placa será reiniciada.");
    restart_requested = true;
    restart_at = millis() + 1000;
}

static void handle_restart_(){
    if(!authorized_()){
        return;
    }

    send_result_(200, "A placa será reiniciada sem salvar alterações.");
    restart_requested = true;
    restart_at = millis() + 1000;
}

static bool start_portal_(){
    if(!prepared){
        active.store(true);
        snprintf(device_id, sizeof(device_id), "%s", wifi_generate_device_id());
        wifi_config_stop_reconnect();
        mqtt_stop();
        machines_finish();
        dosing_pause();
        prepared = true;
    }

    if(!wifi_locked){
        wifi_locked = wifi_config_lock();

        if(!wifi_locked){
            printf("[CONFIG]> Waiting for Wi-Fi to stop. Hold button again to retry.\n");
            return false;
        }
    }

    mqtt_stop();
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false);

    if(!WiFi.mode(WIFI_AP)){
        return false;
    }

    IPAddress ip(192, 168, 4, 1);

    if(!WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0)) || !WiFi.softAP(device_id)){
        return false;
    }

    uint8_t token[16];
    esp_fill_random(token, sizeof(token));

    for(size_t i = 0; i < sizeof(token); i++){
        snprintf(session_token + i * 2, 3, "%02x", token[i]);
    }

    MDNS.end();

    if(MDNS.begin(device_id)){
        MDNS.addService("http", "tcp", 80);
    }

    else {
        printf("[CONFIG]> mDNS failed; use http://192.168.4.1\n");
    }

    server.begin();
    set_led_state(LED_CONFIG_STATE);
    printf("[CONFIG]> AP: %s | http://%s.local | http://192.168.4.1\n", device_id, device_id);
    return true;
}

static void config_task_(void *params){
    const char *headers[] = { "X-Config-Token" };
    server.collectHeaders(headers, 1);
    server.on("/", HTTP_GET, [](){
        server.sendHeader("Cache-Control", "no-store");
        server.send_P(200, "text/html; charset=utf-8", (const char*)config_html_start, config_html_end - config_html_start);
    });
    server.on("/api/config", HTTP_GET, handle_get_config_);
    server.on("/api/config", HTTP_POST, handle_save_);
    server.on("/api/restart", HTTP_POST, handle_restart_);
    server.onNotFound([](){ send_result_(404, "Página não encontrada."); });

    for(;;){
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        if(!start_portal_()){
            printf("[CONFIG]> Portal start failed. Operations remain stopped.\n");
            continue;
        }

        for(;;){
            server.handleClient();

            if(restart_requested && (int32_t)(millis() - restart_at) >= 0){
                ESP.restart();
            }

            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

esp_err_t config_portal_init(void){
    if(portal_task){
        return ESP_ERR_INVALID_STATE;
    }

    return xTaskCreate(config_task_, "config-portal", 12288, NULL, 2, &portal_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void config_portal_open(void){
    if(portal_task){
        xTaskNotifyGive(portal_task);
    }
}

bool config_portal_is_active(void){
    return active.load();
}
