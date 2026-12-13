#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "dosing.h"
#include "etp.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#define __dosing_priv_lib__ static inline
#define DOSING_FILE "/lfs/dosing/dosing.bin"
#define DOSING_TEMP_FILE "/lfs/dosing/dosing.tmp"
#define DOSING_PAIRING_ROUTE 0x1984
#define DOSING_REPORT_ROUTE  0x2084

_Static_assert(sizeof(dosing_report_t) == 36, "Dosing report ABI changed");
_Static_assert(offsetof(dosing_report_t, s_mac) == 20, "Dosing MAC offset changed");
_Static_assert(offsetof(dosing_report_t, status) == 28, "Dosing status offset changed");

typedef struct {
    uint8_t mac[DOSING_MAC_SZ];
} dosing_request_t;

typedef struct {
    uint8_t mac[DOSING_MAC_SZ];
    uint8_t accepted;
} dosing_accept_t;

static uint8_t self_mac[DOSING_MAC_SZ] = { 0 };
static dosing_state_t dosing = { 0 };
static SemaphoreHandle_t lock = NULL;
static TaskHandle_t report_task = NULL;
static bool paused = false;

__dosing_priv_lib__ bool mac_empty_(const uint8_t *mac){
    for(int i = 0; i < DOSING_MAC_SZ; i++){
        if(mac[i] != 0xFF){
            return false;
        }
    }

    return true;
}

__dosing_priv_lib__ bool mac_valid_(const uint8_t *mac){
    static const uint8_t zero[DOSING_MAC_SZ] = { 0 };
    return !(mac[0] & 1) && memcmp(mac, zero, sizeof(zero)) && memcmp(mac, self_mac, sizeof(self_mac));
}

__dosing_priv_lib__ esp_err_t save_mac_(const uint8_t *mac){
    if(mkdir("/lfs/dosing", 0777) != 0 && errno != EEXIST){
        return ESP_FAIL;
    }

    FILE *file = fopen(DOSING_TEMP_FILE, "wb");

    if(!file){
        return ESP_FAIL;
    }

    size_t written = fwrite(mac, 1, DOSING_MAC_SZ, file);
    int closed = fclose(file);

    if(written != DOSING_MAC_SZ || closed || rename(DOSING_TEMP_FILE, DOSING_FILE)){
        remove(DOSING_TEMP_FILE);
        return ESP_FAIL;
    }

    return ESP_OK;
}

__dosing_priv_lib__ esp_err_t load_mac_(){
    FILE *file = fopen(DOSING_FILE, "rb");

    if(!file){
        if(errno != ENOENT){
            return ESP_FAIL;
        }

        memset(dosing.mac, 0xFF, sizeof(dosing.mac));
        return save_mac_(dosing.mac);
    }

    uint8_t mac[DOSING_MAC_SZ];
    size_t read = fread(mac, 1, sizeof(mac), file);
    int extra = fgetc(file);
    bool failed = ferror(file);
    fclose(file);

    if(failed || read != sizeof(mac) || extra != EOF){
        return ESP_ERR_INVALID_SIZE;
    }

    if(!mac_empty_(mac) && !mac_valid_(mac)){
        return ESP_ERR_INVALID_STATE;
    }

    memcpy(dosing.mac, mac, sizeof(mac));
    dosing.paired = !mac_empty_(mac);
    return ESP_OK;
}

static void pairing_event_(etp_event_t *event){
    if(event->len != sizeof(dosing_request_t)){
        return;
    }

    dosing_request_t request;
    memcpy(&request, event->data, sizeof(request));

    if(!mac_valid_(request.mac) || memcmp(request.mac, event->source_mac, sizeof(request.mac))){
        return;
    }

    xSemaphoreTake(lock, portMAX_DELAY);

    if(paused){
        xSemaphoreGive(lock);
        return;
    }

    if(mac_empty_(dosing.mac)){
        esp_err_t err = save_mac_(request.mac);

        if(err){
            xSemaphoreGive(lock);
            printf("[DOSING]> MAC save error: %s\n", esp_err_to_name(err));
            return;
        }

        memcpy(dosing.mac, request.mac, sizeof(dosing.mac));
        dosing.paired = true;
    }

    bool expected = !memcmp(dosing.mac, request.mac, sizeof(dosing.mac));
    xSemaphoreGive(lock);

    if(!expected){
        return;
    }

    dosing_accept_t accept = { .accepted = true };
    memcpy(accept.mac, self_mac, sizeof(accept.mac));
    esp_err_t err = etp_send((const uint8_t*)&accept, sizeof(accept), DOSING_PAIRING_ROUTE, ETP_AUTO_CHANNEL, NULL);

    if(err){
        printf("[DOSING]> Pairing response error: %s\n", esp_err_to_name(err));
    }
}

static void report_event_(etp_event_t *event){
    if(event->len != sizeof(dosing_report_t)){
        return;
    }

    dosing_report_t report;
    memcpy(&report, event->data, sizeof(report));
    xSemaphoreTake(lock, portMAX_DELAY);

    if(paused || !dosing.paired || memcmp(report.s_mac, dosing.mac, sizeof(dosing.mac)) ||
       memcmp(event->source_mac, dosing.mac, sizeof(dosing.mac))){
        xSemaphoreGive(lock);
        return;
    }

    dosing.report = report;
    dosing.report_valid = true;
    dosing.last_report_ms = esp_timer_get_time() / 1000;
    bool was_online = dosing.online;
    dosing.online = true;
    xSemaphoreGive(lock);

    if(!was_online){
        printf("[DOSING]> Online\n");
    }

    printf("[DOSING]> I=%.2f OP=%u%u%u%u pumps=%u%u%u%u status=%d mode=%d\n",
        (double)report.io.input.i,
        report.io.input.opx[0], report.io.input.opx[1], report.io.input.opx[2], report.io.input.opx[3],
        report.io.output.pumps[0], report.io.output.pumps[1], report.io.output.pumps[2], report.io.output.pumps[3],
        report.status, report.mode);
}

static void dosing_event_(etp_event_t *event){
    if(!event || !event->data || !event->from){
        return;
    }

    xSemaphoreTake(lock, portMAX_DELAY);
    bool stopped = paused;
    xSemaphoreGive(lock);

    if(stopped){
        return;
    }

    switch(event->route){
        case DOSING_PAIRING_ROUTE:
            pairing_event_(event);
            break;

        case DOSING_REPORT_ROUTE:
            report_event_(event);
            break;

        default:
            break;
    }
}

__dosing_priv_lib__ void update_online_(){
    if(dosing.online && esp_timer_get_time() / 1000 - dosing.last_report_ms >= DOSING_REPORT_TIMEOUT_MS){
        dosing.online = false;
        printf("[DOSING]> Offline\n");
    }
}

static void dosing_report_task_(void *params){
    dosing_request_t request;
    memcpy(request.mac, self_mac, sizeof(request.mac));
    TickType_t last = xTaskGetTickCount();

    for(;;){
        xSemaphoreTake(lock, portMAX_DELAY);
        update_online_();
        bool paired = dosing.paired && !paused;
        xSemaphoreGive(lock);

        if(paired){
            esp_err_t err = etp_send((const uint8_t*)&request, sizeof(request), DOSING_REPORT_ROUTE, ETP_AUTO_CHANNEL, NULL);

            if(err){
                printf("[DOSING]> Report request error: %s\n", esp_err_to_name(err));
            }
        }

        vTaskDelayUntil(&last, pdMS_TO_TICKS(DOSING_REPORT_INTERVAL_MS));
    }
}

bool dosing_get_state(dosing_state_t *state){
    if(!lock || !state){
        return false;
    }

    xSemaphoreTake(lock, portMAX_DELAY);
    update_online_();
    *state = dosing;
    xSemaphoreGive(lock);
    return true;
}

void dosing_pause(void){
    if(!lock){
        return;
    }

    xSemaphoreTake(lock, portMAX_DELAY);
    paused = true;
    dosing.online = false;
    xSemaphoreGive(lock);
}

esp_err_t dosing_init(void){
    if(lock){
        return ESP_ERR_INVALID_STATE;
    }

    memset(&dosing, 0, sizeof(dosing));
    paused = false;
    esp_err_t err = esp_read_mac(self_mac, ESP_MAC_WIFI_STA);

    if(!err){
        err = load_mac_();
    }

    if(err){
        return err;
    }

    lock = xSemaphoreCreateMutex();

    if(!lock){
        return ESP_ERR_NO_MEM;
    }

    etp_socket_t socket = { .auth.id = "laundryctrl", .transmission.channel = ETP_AUTO_CHANNEL };
    memset(socket.auth.key, 0x77, sizeof(socket.auth.key));
    memset(socket.auth.peer, 0xFF, sizeof(socket.auth.peer));
    err = etp_init(&socket, dosing_event_, false, 4096);

    if(!err && xTaskCreate(dosing_report_task_, "dosing-report", 4096, NULL, 1, &report_task) != pdPASS){
        etp_deinit();
        err = ESP_ERR_NO_MEM;
    }

    if(err){
        vSemaphoreDelete(lock);
        lock = NULL;
        return err;
    }

    printf("[DOSING]> Controller MAC: %02X:%02X:%02X:%02X:%02X:%02X\n", self_mac[0], self_mac[1], self_mac[2], self_mac[3], self_mac[4], self_mac[5]);
    return ESP_OK;
}
