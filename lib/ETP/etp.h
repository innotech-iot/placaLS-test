#ifndef __libetp_etp_h__
#define __libetp_etp_h__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "esp_now.h"

#define ETP_KEY_LEN 6
#define ETP_PEER_LEN 6
#define ETP_LMK_LEN 16
#define ETP_ID_MAX_LEN 16
#define ETP_DATA_MAX_SIZE 128
#define ETP_HEADER_ACHLOR_LEN 6
#define ETP_MESSAGE_PROTOCOL_SIZE sizeof(etp_message_t)

typedef unsigned int etp_route_t;

typedef enum {
    ETP_AUTO_CHANNEL,
    ETP_CHANNEL_1,
    ETP_CHANNEL_2,
    ETP_CHANNEL_3,
    ETP_CHANNEL_4,
    ETP_CHANNEL_5,
    ETP_CHANNEL_6,
    ETP_CHANNEL_7,
    ETP_CHANNEL_8,
    ETP_CHANNEL_9,
    ETP_CHANNEL_10,
    ETP_CHANNEL_11
} etp_channel_t;

typedef struct {
    struct {
        char id[ETP_ID_MAX_LEN + 1];
        uint8_t key[ETP_KEY_LEN];
        uint8_t peer[ETP_PEER_LEN];
        uint8_t lmk[ETP_LMK_LEN];
    } auth;

    struct {
        etp_channel_t channel;
    } transmission;
} etp_socket_t;

typedef struct {
    char magic[ETP_HEADER_ACHLOR_LEN];
    etp_route_t route;
    uint16_t version;
    uint16_t data_len;
} etp_header_t;

/* Same wire layout as ldry_dosing ETP; no local off-channel scratch prefix. */
typedef struct {
    uint8_t data[ETP_DATA_MAX_SIZE];
    etp_header_t header;
    etp_socket_t from;
    uint16_t crc;
} etp_message_t;

typedef struct {
    uint8_t *data;
    size_t len;
    etp_socket_t *from;
    etp_route_t route;
    uint8_t source_mac[ETP_PEER_LEN];
} etp_event_t;

typedef void (*etp_event_callback_t)(etp_event_t*);

#ifdef __cplusplus
extern "C" {
#endif

/* Wi-Fi must already be started. This controller uses broadcast, no link
 * encryption, and the current STA channel to preserve its MQTT connection.
 * Callback data is valid only until the callback returns. */
esp_err_t etp_init(etp_socket_t *socket, etp_event_callback_t callback, bool encrypt, size_t stack_size);
esp_err_t etp_send(const uint8_t *data, size_t data_len, etp_route_t route, etp_channel_t channel, uint8_t *buf);
void etp_deinit(void);
bool etp_is_started(void);

#ifdef __cplusplus
}
#endif

#endif
