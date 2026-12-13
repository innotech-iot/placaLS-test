#!/usr/bin/env python3
"""Exercise controller persistence, reconnects and report monitoring without ESP hardware."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MOCK = r'''
#ifndef MOCK_H
#define MOCK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef int esp_err_t;
typedef unsigned TickType_t;
typedef void *SemaphoreHandle_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_ARG 1
#define ESP_ERR_INVALID_STATE 2
#define ESP_ERR_INVALID_SIZE 3
#define ESP_ERR_NO_MEM 4
#define ESP_MAC_WIFI_STA 0
#define pdPASS 1
#define portMAX_DELAY 0xffffffffU
#define pdMS_TO_TICKS(ms) (ms)
#define ETP_AUTO_CHANNEL 0
typedef struct { struct { char id[17]; uint8_t key[6], peer[6]; } auth; struct { int channel; } transmission; } etp_socket_t;
typedef struct { uint8_t *data; size_t len; etp_socket_t *from; unsigned route; uint8_t source_mac[6]; } etp_event_t;
typedef void (*etp_event_callback_t)(etp_event_t *);
esp_err_t esp_read_mac(uint8_t *, int);
const char *esp_err_to_name(esp_err_t);
int64_t esp_timer_get_time(void);
SemaphoreHandle_t xSemaphoreCreateMutex(void);
void vSemaphoreDelete(SemaphoreHandle_t);
int xSemaphoreTake(SemaphoreHandle_t, unsigned);
int xSemaphoreGive(SemaphoreHandle_t);
int xTaskCreate(TaskFunction_t, const char *, unsigned, void *, int, TaskHandle_t *);
TickType_t xTaskGetTickCount(void);
void vTaskDelayUntil(TickType_t *, TickType_t);
esp_err_t etp_init(etp_socket_t *, etp_event_callback_t, bool, size_t);
void etp_deinit(void);
esp_err_t etp_send(const uint8_t *, size_t, unsigned, int, uint8_t *);
#endif
'''
TEST = r'''
#include <assert.h>
#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "mock.h"

static bool fail_write, fail_rename, fail_send, fail_create;
static const char *local_path(const char *path){
    if(!strcmp(path, "/lfs/dosing")) return "dosing";
    if(!strcmp(path, "/lfs/dosing/dosing.bin")) return "dosing/dosing.bin";
    if(!strcmp(path, "/lfs/dosing/dosing.tmp")) return "dosing/dosing.tmp";
    abort();
}
static FILE *local_fopen(const char *path, const char *mode){
    if(fail_write && strchr(mode, 'w')){ errno = EIO; return NULL; }
    return fopen(local_path(path), mode);
}
static int local_mkdir(const char *path, unsigned mode){ return mkdir(local_path(path), mode); }
static int local_remove(const char *path){ return remove(local_path(path)); }
static int local_rename(const char *src, const char *dst){
    if(fail_rename){ errno = EIO; return -1; }
    return rename(local_path(src), local_path(dst));
}
#define fopen local_fopen
#define mkdir local_mkdir
#define remove local_remove
#define rename local_rename
#include "dosing.c"
#undef fopen
#undef mkdir
#undef remove
#undef rename

static const uint8_t controller[6] = {2,1,2,3,4,5};
static const uint8_t first[6] = {2,6,7,8,9,10};
static const uint8_t second[6] = {2,6,7,8,9,11};
static int64_t now = 1000;
static int sent, deleted;
static unsigned last_route;
static size_t last_len;
static uint8_t last_data[128];
static TaskFunction_t worker;
static etp_event_callback_t receiver;
static jmp_buf step_exit;

esp_err_t esp_read_mac(uint8_t *mac, int type){ memcpy(mac, controller, 6); return ESP_OK; }
const char *esp_err_to_name(esp_err_t err){ return "test error"; }
int64_t esp_timer_get_time(void){ return now * 1000; }
SemaphoreHandle_t xSemaphoreCreateMutex(void){ return (void *)1; }
void vSemaphoreDelete(SemaphoreHandle_t handle){ deleted++; }
int xSemaphoreTake(SemaphoreHandle_t handle, unsigned ticks){ return 1; }
int xSemaphoreGive(SemaphoreHandle_t handle){ return 1; }
int xTaskCreate(TaskFunction_t fn, const char *name, unsigned stack, void *arg, int priority, TaskHandle_t *handle){
    if(fail_create) return 0;
    worker = fn; *handle = (void *)1; return pdPASS;
}
TickType_t xTaskGetTickCount(void){ return now; }
void vTaskDelayUntil(TickType_t *last, TickType_t interval){ assert(interval == 10000); longjmp(step_exit, 1); }
esp_err_t etp_init(etp_socket_t *socket, etp_event_callback_t callback, bool encrypt, size_t stack){
    assert(!encrypt && socket->transmission.channel == ETP_AUTO_CHANNEL);
    for(int i = 0; i < 6; i++) assert(socket->auth.key[i] == 0x77 && socket->auth.peer[i] == 0xFF);
    receiver = callback; return ESP_OK;
}
void etp_deinit(void){}
esp_err_t etp_send(const uint8_t *data, size_t len, unsigned route, int channel, uint8_t *buf){
    assert(channel == ETP_AUTO_CHANNEL && len <= sizeof(last_data));
    memcpy(last_data, data, len); last_len = len; last_route = route; sent++;
    return fail_send ? ESP_FAIL : ESP_OK;
}
static void step(void){ if(!setjmp(step_exit)) worker(NULL); }
static void reboot(void){ lock = NULL; report_task = NULL; }
static void saved_is(const uint8_t *mac){
    FILE *file = fopen("dosing/dosing.bin", "rb"); assert(file);
    uint8_t bytes[6]; assert(fread(bytes, 1, 6, file) == 6 && fgetc(file) == EOF);
    fclose(file); assert(!memcmp(bytes, mac, 6));
}
static void overwrite(const uint8_t *data, size_t len){
    FILE *file = fopen("dosing/dosing.bin", "wb"); assert(file);
    assert(fwrite(data, 1, len, file) == len); assert(!fclose(file));
}

int main(void){
    dosing_state_t state;
    assert(!dosing_get_state(&state));
    fail_create = true;
    assert(dosing_init() == ESP_ERR_NO_MEM && !lock && deleted == 1);
    fail_create = false;
    assert(dosing_init() == ESP_OK);
    uint8_t empty[6]; memset(empty, 0xFF, 6); saved_is(empty);
    assert(dosing_get_state(&state) && !state.paired && !state.online && !state.report_valid);
    assert(dosing_init() == ESP_ERR_INVALID_STATE);
    step(); assert(!sent);

    etp_socket_t from = { 0 };
    dosing_request_t request;
    memcpy(request.mac, first, 6);
    etp_event_t event = { .data = (uint8_t*)&request, .len = sizeof(request), .from = &from, .route = DOSING_PAIRING_ROUTE };
    memcpy(event.source_mac, first, 6);
    receiver(NULL);
    event.len--; receiver(&event); assert(!sent); event.len++;
    memcpy(request.mac, controller, 6); receiver(&event); assert(!sent);
    memset(request.mac, 0, 6); receiver(&event); assert(!sent);
    memcpy(request.mac, first, 6); memcpy(event.source_mac, second, 6); receiver(&event); assert(!sent);
    memcpy(event.source_mac, first, 6);
    fail_write = true; receiver(&event); assert(!sent && !dosing.paired); saved_is(empty);
    fail_write = false; fail_rename = true; receiver(&event); assert(!sent && !dosing.paired); saved_is(empty);
    fail_rename = false; fail_send = true; receiver(&event);
    assert(dosing.paired); saved_is(first); /* Durable before acknowledgement. */
    fail_send = false; receiver(&event);
    assert(last_route == DOSING_PAIRING_ROUTE && last_len == 7 && last_data[6] == 1 && !memcmp(last_data, controller, 6));

    int before = sent;
    memcpy(request.mac, second, 6); memcpy(event.source_mac, second, 6);
    receiver(&event); assert(sent == before); saved_is(first);
    step(); assert(sent == before + 1 && last_route == DOSING_REPORT_ROUTE && last_len == 6 && !memcmp(last_data, controller, 6));

    dosing_report_t report = { .io.input.i = 1.25f, .status = DOSING_STATUS_OPERATING, .mode = DOSING_MODE_SLAVE };
    memcpy(report.s_mac, first, 6);
    event.data = (uint8_t*)&report; event.len = sizeof(report); event.route = DOSING_REPORT_ROUTE;
    receiver(&event); assert(!dosing.report_valid); /* Physical sender still second. */
    memcpy(event.source_mac, first, 6);
    event.len--; receiver(&event); assert(!dosing.report_valid); event.len++;
    receiver(&event);
    assert(dosing_get_state(&state) && state.online && state.report_valid && state.report.io.input.i == 1.25f);
    now += DOSING_REPORT_TIMEOUT_MS - 1;
    assert(dosing_get_state(&state) && state.online);
    now++; assert(dosing_get_state(&state) && !state.online && state.report_valid && state.paired);
    receiver(&event); assert(dosing_get_state(&state) && state.online);

    reboot(); assert(dosing_init() == ESP_OK && dosing.paired && !dosing.online);
    saved_is(first); before = sent; step(); assert(sent == before + 1);
    event.data = (uint8_t*)&request; event.len = sizeof(request); event.route = DOSING_PAIRING_ROUTE;
    memcpy(request.mac, second, 6); memcpy(event.source_mac, second, 6);
    before = sent; receiver(&event); assert(sent == before); saved_is(first);
    memcpy(request.mac, first, 6); memcpy(event.source_mac, first, 6);
    receiver(&event); assert(sent == before + 1);

    reboot(); overwrite(first, 5); assert(dosing_init() == ESP_ERR_INVALID_SIZE && !lock);
    uint8_t seven[7] = {2,1,2,3,4,5,6}; overwrite(seven, 7);
    assert(dosing_init() == ESP_ERR_INVALID_SIZE && !lock);
    uint8_t partial[6] = {0xFE,0xFF,0xFF,0xFF,0xFF,0xFF}; overwrite(partial, 6);
    assert(dosing_init() == ESP_OK && dosing.paired); /* One non-FF byte closes enrollment. */
    before = sent; receiver(&event); assert(sent == before); saved_is(partial);
    reboot(); uint8_t zero[6] = {0}; overwrite(zero, 6);
    assert(dosing_init() == ESP_ERR_INVALID_STATE && !lock);
    puts("PASS: six-byte persistence, all-FF enrollment, durable pairing, same-peer reconnect, rejection of other peers, 10s reports, timeout/recovery and corrupt-file handling");
}
'''

with tempfile.TemporaryDirectory(prefix="placals-dosing-test-") as directory:
    temp = Path(directory)
    (temp / "mock.h").write_text(MOCK)
    for name in ["esp_err.h", "etp.h", "esp_mac.h", "esp_timer.h",
                 "freertos/FreeRTOS.h", "freertos/task.h", "freertos/semphr.h"]:
        target = temp / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text('#include "mock.h"\n')
    (temp / "test.c").write_text(TEST)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-I", str(temp), "-I", str(ROOT / "lib/dosing"),
                    str(temp / "test.c"), "-o", str(temp / "test")], check=True)
    subprocess.run([str(temp / "test")], cwd=temp, check=True)
