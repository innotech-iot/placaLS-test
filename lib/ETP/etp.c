#include <stddef.h>

#include "etp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define __etp_priv_lib__ static inline

_Static_assert(sizeof(etp_message_t) == 200, "ETP wire size changed");
_Static_assert(offsetof(etp_message_t, header) == 128, "ETP header offset changed");
_Static_assert(offsetof(etp_message_t, from) == 144, "ETP sender offset changed");
_Static_assert(offsetof(etp_message_t, crc) == 196, "ETP CRC offset changed");

typedef struct {
    uint8_t data[ETP_MESSAGE_PROTOCOL_SIZE];
    uint8_t mac[ETP_PEER_LEN];
} etp_received_t;

static etp_socket_t socket_ = { 0 };
static etp_event_callback_t event_callback = NULL;
static QueueHandle_t event_queue = NULL;
static TaskHandle_t event_task = NULL;
static bool started = false;

__etp_priv_lib__ uint16_t etp_crc16_(const uint8_t *data, size_t len){
    uint16_t crc = 0xFFFF;

    for(size_t i = 0; i < len; i++){
        crc ^= data[i];

        for(int bit = 0; bit < 8; bit++){
            crc = crc & 1 ? (crc >> 1) ^ 0xA001 : crc >> 1;
        }
    }

    return crc;
}

static void on_data_recv_(const esp_now_recv_info_t *info, const uint8_t *data, int len){
    if(!event_queue || !info || !info->src_addr || !data || len != ETP_MESSAGE_PROTOCOL_SIZE){
        return;
    }

    etp_received_t received;
    memcpy(received.data, data, sizeof(received.data));
    memcpy(received.mac, info->src_addr, sizeof(received.mac));
    xQueueSend(event_queue, &received, 0);
}

static void etp_event_task_(void *params){
    etp_received_t received;

    for(;;){
        if(xQueueReceive(event_queue, &received, portMAX_DELAY) != pdTRUE){
            continue;
        }

        etp_message_t msg = { 0 };
        memcpy(&msg, received.data, sizeof(msg));

        /* The dosing protocol uses the first six bytes of "SMARTLY". */
        if(memcmp(msg.header.magic, "SMARTLY", ETP_HEADER_ACHLOR_LEN) || msg.header.version != 1 ||
           !msg.header.data_len || msg.header.data_len > ETP_DATA_MAX_SIZE ||
           memcmp(msg.from.auth.key, socket_.auth.key, ETP_KEY_LEN) ||
           etp_crc16_(msg.data, msg.header.data_len) != msg.crc){
            continue;
        }

        etp_event_t event = {
            .data = msg.data,
            .len = msg.header.data_len,
            .from = &msg.from,
            .route = msg.header.route
        };
        memcpy(event.source_mac, received.mac, sizeof(event.source_mac));
        event_callback(&event);
    }
}

esp_err_t etp_init(etp_socket_t *socket, etp_event_callback_t callback, bool encrypt, size_t stack_size){
    if(started){
        return ESP_ERR_INVALID_STATE;
    }

    if(!socket || !callback || !socket->auth.id[0] || encrypt ||
       socket->transmission.channel != ETP_AUTO_CHANNEL){
        return ESP_ERR_INVALID_ARG;
    }

    event_queue = xQueueCreate(8, sizeof(etp_received_t));

    if(!event_queue){
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = esp_now_init();

    if(err){
        vQueueDelete(event_queue);
        event_queue = NULL;
        return err;
    }

    esp_now_peer_info_t peer = { .channel = 0, .ifidx = WIFI_IF_STA, .encrypt = false };
    memcpy(peer.peer_addr, socket->auth.peer, ETP_PEER_LEN);
    err = esp_now_add_peer(&peer);

    if(!err){
        err = esp_now_register_recv_cb(on_data_recv_);
    }

    if(!err){
        socket_ = *socket;
        socket_.auth.id[ETP_ID_MAX_LEN] = '\0';
        event_callback = callback;

        if(xTaskCreate(etp_event_task_, "etp-event", stack_size, NULL, 1, &event_task) != pdPASS){
            err = ESP_ERR_NO_MEM;
        }
    }

    if(err){
        esp_now_unregister_recv_cb();
        esp_now_deinit();
        vQueueDelete(event_queue);
        event_queue = NULL;
        event_callback = NULL;
        return err;
    }

    started = true;
    return ESP_OK;
}

esp_err_t etp_send(const uint8_t *data, size_t data_len, etp_route_t route, etp_channel_t channel, uint8_t *buf){
    if(!started){
        return ESP_ERR_INVALID_STATE;
    }

    if(!data || !data_len || data_len > ETP_DATA_MAX_SIZE){
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t primary;
    wifi_second_chan_t secondary;
    esp_err_t err = esp_wifi_get_channel(&primary, &secondary);

    if(err){
        return err;
    }

    if(channel != ETP_AUTO_CHANNEL && channel != primary){
        return ESP_ERR_INVALID_ARG;
    }

    etp_message_t message = { 0 };
    etp_message_t *msg = buf ? (etp_message_t*)buf : &message;
    memset(msg, 0, sizeof(*msg));
    memcpy(msg->data, data, data_len);
    memcpy(msg->header.magic, "SMARTLY", ETP_HEADER_ACHLOR_LEN);
    msg->header.route = route;
    msg->header.version = 1;
    msg->header.data_len = data_len;
    msg->from = socket_;
    msg->from.transmission.channel = primary;
    msg->crc = etp_crc16_(data, data_len);

    return esp_now_send(socket_.auth.peer, (const uint8_t*)msg, ETP_MESSAGE_PROTOCOL_SIZE);
}

void etp_deinit(){
    if(!started){
        return;
    }

    started = false;
    esp_now_unregister_recv_cb();
    esp_now_deinit();
    vTaskDelete(event_task);
    event_task = NULL;
    vQueueDelete(event_queue);
    event_queue = NULL;
    event_callback = NULL;
}

bool etp_is_started(){
    return started;
}
