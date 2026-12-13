#!/usr/bin/env python3
"""Verify real ETP serialization, receive validation and ESP-NOW source metadata."""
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
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_INVALID_ARG 1
#define ESP_ERR_INVALID_STATE 2
#define ESP_ERR_NO_MEM 3
#define WIFI_IF_STA 0
#define pdPASS 1
#define pdTRUE 1
#define portMAX_DELAY 0xffffffffU
typedef void *QueueHandle_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
typedef int wifi_second_chan_t;
typedef struct { uint8_t peer_addr[6]; uint8_t channel; int ifidx; bool encrypt; } esp_now_peer_info_t;
typedef struct { uint8_t *src_addr; } esp_now_recv_info_t;
typedef void (*esp_now_recv_cb_t)(const esp_now_recv_info_t *, const uint8_t *, int);
esp_err_t esp_now_init(void);
esp_err_t esp_now_deinit(void);
esp_err_t esp_now_add_peer(const esp_now_peer_info_t *);
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t);
esp_err_t esp_now_unregister_recv_cb(void);
esp_err_t esp_now_send(const uint8_t *, const uint8_t *, size_t);
esp_err_t esp_wifi_get_channel(uint8_t *, wifi_second_chan_t *);
QueueHandle_t xQueueCreate(unsigned, unsigned);
void vQueueDelete(QueueHandle_t);
int xQueueSend(QueueHandle_t, const void *, unsigned);
int xQueueReceive(QueueHandle_t, void *, unsigned);
int xTaskCreate(TaskFunction_t, const char *, unsigned, void *, int, TaskHandle_t *);
void vTaskDelete(TaskHandle_t);
#endif
'''
TEST = r'''
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include "mock.h"
#include "etp.c"
static TaskFunction_t worker;
static esp_now_recv_cb_t receiver;
static uint8_t queue_buf[256], sent_buf[256];
static size_t item_size, sent_size;
static bool queued, fail_task;
static int events, channel = 6;
static jmp_buf done;
static const uint8_t physical_mac[6] = {2,3,4,5,6,7};

esp_err_t esp_now_init(void){ return ESP_OK; }
esp_err_t esp_now_deinit(void){ return ESP_OK; }
esp_err_t esp_now_add_peer(const esp_now_peer_info_t *peer){
    assert(peer->channel == 0 && !peer->encrypt);
    for(int i = 0; i < 6; i++) assert(peer->peer_addr[i] == 255);
    return ESP_OK;
}
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t cb){ receiver = cb; return ESP_OK; }
esp_err_t esp_now_unregister_recv_cb(void){ receiver = NULL; return ESP_OK; }
esp_err_t esp_now_send(const uint8_t *mac, const uint8_t *data, size_t len){
    assert(len == 200); memcpy(sent_buf, data, len); sent_size = len; return ESP_OK;
}
esp_err_t esp_wifi_get_channel(uint8_t *primary, wifi_second_chan_t *secondary){ *primary = channel; *secondary = 0; return ESP_OK; }
QueueHandle_t xQueueCreate(unsigned depth, unsigned sz){ item_size = sz; assert(sz <= sizeof(queue_buf)); return (void*)1; }
void vQueueDelete(QueueHandle_t queue){}
int xQueueSend(QueueHandle_t queue, const void *data, unsigned wait){ memcpy(queue_buf, data, item_size); queued = true; return 1; }
int xQueueReceive(QueueHandle_t queue, void *data, unsigned wait){
    if(!queued) longjmp(done, 1);
    memcpy(data, queue_buf, item_size); queued = false; return 1;
}
int xTaskCreate(TaskFunction_t fn, const char *name, unsigned stack, void *arg, int priority, TaskHandle_t *handle){
    if(fail_task) return 0;
    worker = fn; *handle = (void*)1; return pdPASS;
}
void vTaskDelete(TaskHandle_t task){}
static void callback(etp_event_t *event){
    events++;
    assert(event->len == 6 && event->route == 0x2084 && event->from->transmission.channel == (etp_channel_t)channel);
    assert(!memcmp(event->source_mac, physical_mac, 6));
}
static void receive_frame(etp_message_t *message){
    esp_now_recv_info_t info = { .src_addr = (uint8_t*)physical_mac };
    receiver(&info, (const uint8_t*)message, sizeof(*message));
    if(!setjmp(done)) worker(NULL);
}
int main(void){
    etp_socket_t socket = { .auth.id = "laundryctrl", .transmission.channel = ETP_AUTO_CHANNEL };
    memset(socket.auth.key, 0x77, 6); memset(socket.auth.peer, 255, 6);
    assert(etp_init(NULL, callback, false, 4096) == ESP_ERR_INVALID_ARG);
    fail_task = true; assert(etp_init(&socket, callback, false, 4096) == ESP_ERR_NO_MEM && !event_queue);
    fail_task = false; assert(etp_init(&socket, callback, false, 4096) == ESP_OK);
    assert(etp_init(&socket, callback, false, 4096) == ESP_ERR_INVALID_STATE);
    assert(etp_crc16_((const uint8_t*)"123456789", 9) == 0x4B37);
    uint8_t request[6] = {2,1,2,3,4,5};
    assert(etp_send(request, 6, 0x2084, ETP_AUTO_CHANNEL, NULL) == ESP_OK && sent_size == 200);
    etp_message_t expected = { 0 };
    memcpy(expected.data, request, 6); memcpy(expected.header.magic, "SMARTL", 6);
    expected.header.route = 0x2084; expected.header.version = 1; expected.header.data_len = 6;
    expected.from = socket; expected.from.transmission.channel = channel;
    expected.crc = etp_crc16_(request, 6);
    assert(!memcmp(sent_buf, &expected, sizeof(expected)));
    receive_frame(&expected); assert(events == 1);
    expected.crc ^= 1; receive_frame(&expected); assert(events == 1); expected.crc ^= 1;
    expected.from.auth.key[0] ^= 1; receive_frame(&expected); assert(events == 1); expected.from.auth.key[0] ^= 1;
    expected.header.version = 2; receive_frame(&expected); assert(events == 1); expected.header.version = 1;
    expected.header.data_len = 129; receive_frame(&expected); assert(events == 1); expected.header.data_len = 6;
    expected.header.magic[0] = 'X'; receive_frame(&expected); assert(events == 1); expected.header.magic[0] = 'S';
    channel = 11; assert(etp_send(request, 6, 0x2084, ETP_AUTO_CHANNEL, NULL) == ESP_OK);
    etp_message_t transmitted; memcpy(&transmitted, sent_buf, sizeof(transmitted));
    assert(transmitted.from.transmission.channel == 11);
    assert(etp_send(request, 6, 0x2084, ETP_CHANNEL_7, NULL) == ESP_ERR_INVALID_ARG);
    etp_deinit(); assert(!etp_is_started() && !event_queue);
    assert(etp_send(request, 6, 0x2084, ETP_AUTO_CHANNEL, NULL) == ESP_ERR_INVALID_STATE);
    puts("PASS: 200-byte ETP wire layout, SMARTL marker, CRC vector, invalid-frame rejection, physical MAC forwarding, current-channel sending and initialization cleanup");
}
'''
with tempfile.TemporaryDirectory(prefix="placals-etp-test-") as directory:
    temp = Path(directory)
    (temp / "mock.h").write_text(MOCK)
    for name in ["esp_now.h", "esp_wifi.h", "freertos/FreeRTOS.h", "freertos/queue.h", "freertos/task.h"]:
        target = temp / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text('#include "mock.h"\n')
    (temp / "test.c").write_text(TEST)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-I", str(temp), "-I", str(ROOT / "lib/ETP"),
                    str(temp / "test.c"), "-o", str(temp / "test")], check=True)
    subprocess.run([str(temp / "test")], check=True)
