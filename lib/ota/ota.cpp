#include "ota.h"
#include "mqtt.h"
#include "led.h"
#include "machine.h"
#include "macros/macros.h"

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define OTA_TASK_STACK_SIZE 8192
#define OTA_TASK_PRIORITY   1
#define OTA_BUFFER_SIZE     2048

typedef struct {
    const char *url;
} ota_params_t;

static void ota_task(void *params);

void ota_start(const char *url){
    if(url == NULL){
        return;
    }

    machines_finish();
    set_led_state(LED_UPDATING_STATE);

    ota_params_t *ota = new ota_params_t;
    ota->url = url;

    xTaskCreate(ota_task, "ota", OTA_TASK_STACK_SIZE, ota, OTA_TASK_PRIORITY, NULL);
}

static void ota_task(void *params){
    ota_params_t *ota = (ota_params_t *)params;

    WiFiClientSecure client;
    HTTPClient http;

    printf("[OTA]> Starting OTA: %s\n", ota->url);
    client.setInsecure();

    if(!http.begin(client, ota->url)){
        printf("[OTA]> Failed to initialize HTTP\n");
        delete ota;
        ESP.restart();
        vTaskDelete(NULL);
        return;
    }

    int http_code = http.GET();

    if(http_code != HTTP_CODE_OK){
        printf("[OTA]> HTTP error: %d\n", http_code);
        http.end();
        delete ota;
        ESP.restart();
        vTaskDelete(NULL);
        return;
    }

    int content_length = http.getSize();

    if(content_length <= 0){
        printf("[OTA]> Invalid content length\n");
        http.end();
        delete ota;
        ESP.restart();
        vTaskDelete(NULL);
        return;
    }

    printf("[OTA]> Content length: %d bytes\n", content_length);

    if(!Update.begin(content_length)){
        printf("[OTA]> Update.begin failed\n");
        http.end();
        delete ota;
        ESP.restart();
        vTaskDelete(NULL);
        return;
    }

    WiFiClient *stream = http.getStreamPtr();

    uint8_t buffer[OTA_BUFFER_SIZE];

    size_t total_written = 0;
    int last_percentage = -1;

    while(http.connected() && total_written < (size_t)content_length){
        size_t available = stream->available();

        if(available == 0){
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        size_t to_read = available;

        if(to_read > sizeof(buffer)){
            to_read = sizeof(buffer);
        }

        size_t read = stream->readBytes(buffer, to_read);

        if(read == 0){
            continue;
        }

        size_t written = Update.write(buffer, read);

        if(written != read){
            printf("[OTA]> Write error\n");

            Update.abort();
            http.end();
            delete ota;
            ESP.restart();
            vTaskDelete(NULL);
            return;
        }

        total_written += written;
        int percentage = ((uint64_t)total_written * 100) / content_length;

        if(percentage != last_percentage){
            last_percentage = percentage;
            printf("[OTA]> Progress: %d%% (%u / %u)\n", percentage, (unsigned)total_written, (unsigned)content_length);

            char up_stats_str[32] = { 0 };
            sprintf(up_stats_str, "{'status': '%d.0 %%'}", percentage);

            mqtt_publish(up_stats_str, MQTT_INSTALLATION_TOPIC);
        }
    }

    if(total_written != (size_t)content_length){
        printf("[OTA]> Download incomplete: %u / %u\n", (unsigned)total_written, (unsigned)content_length);
        mqtt_publish("{'status': 'failed'}", MQTT_INSTALLATION_TOPIC);
        __delay__(200);

        Update.abort();
        http.end();
        delete ota;
        ESP.restart();
        vTaskDelete(NULL);
        return;
    }

    if(!Update.end()){
        printf("[OTA]> Update.end failed: %s\n", Update.errorString());
        mqtt_publish("{'status': 'failed'}", MQTT_INSTALLATION_TOPIC);
        __delay__(200);

        http.end();
        delete ota;
        ESP.restart();
        vTaskDelete(NULL);
        return;
    }

    if(!Update.isFinished()){
        printf("[OTA]> Update is not finished\n");
        mqtt_publish("{'status': 'failed'}", MQTT_INSTALLATION_TOPIC);
        __delay__(200);

        http.end();
        delete ota;
        ESP.restart();
        vTaskDelete(NULL);
        return;
    }

    printf("[OTA]> OTA completed successfully\n");
    mqtt_publish("{'status': 'completed'}", MQTT_INSTALLATION_TOPIC);
    __delay__(200);

    http.end();
    delete ota;

    vTaskDelay(pdMS_TO_TICKS(1000));
    ESP.restart();

    vTaskDelete(NULL);
}
