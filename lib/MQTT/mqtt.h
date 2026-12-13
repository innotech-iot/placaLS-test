#ifndef __libmqtt_mqtt_h__
#define __libmqtt_mqtt_h__

#include <stdbool.h>
#include "esp_err.h"

#define MQTT_BUFFER_SIZE   4096
#define MQTT_DEFAULT_URI   "mqtt://192.168.0.9:1883"
#define MQTT_NUM_OF_TOPICS (MQTT_NUM_OF_PUB_TOPICS + MQTT_NUM_OF_SUB_TOPICS)
// "mqtts://mqtt-staging.laundryin.com.br:43703"

typedef struct {
    const char *uri;
    const char *client_id;
    const char *ca_path;
    const char *cert_path;
    const char *pkey_path;
} mqtt_conn_t;

typedef enum {
    MQTT_ACTION_RES_TOPIC,
    MQTT_LOG_RES_TOPIC,
    MQTT_STATUS_TOPIC,
    MQTT_LWT_TOPIC,
    MQTT_CONFIG_PUMPS_TM_RES_TOPIC,
    MQTT_CONFIG_CURRENT_RES_TOPIC,
    MQTT_CONFIG_PULSE_RES_TOPIC,
    MQTT_CONFIG_CONFIRM_RES_TOPIC,
    MQTT_BROKER_REQ_CA_TOPIC,
    MQTT_BROKER_REQ_CERTIFICATE_TOPIC,
    MQTT_BROKER_REQ_KEY_TOPIC,
    MQTT_BROKER_REGISTER_RES_TOPIC,
    MQTT_INSTALLATION_TOPIC,
    MQTT_UNLOCK_RES_TOPIC,
    MQTT_TIMESTAMP_REQ_TOPIC,
    MQTT_NUM_OF_PUB_TOPICS
} mqtt_publish_topics_t;

typedef enum {
    MQTT_ACTION_REQ_TOPIC,
    MQTT_LOG_REQ_TOPIC,
    MQTT_WASHING_CLEAN_TOPIC,
    MQTT_DEBUG_TOPIC,
    MQTT_SET_SOFTWARE_MODE,
    MQTT_CONFIG_PUMPS_TM_TOPIC,
    MQTT_CONFIG_CURRENT_TOPIC,
    MQTT_CONFIG_PULSE_TOPIC,
    MQTT_CONFIG_CONFIRM_TOPIC,
    MQTT_BROKER_RES_CA_TOPIC,
    MQTT_BROKER_RES_CERTIFICATE_TOPIC,
    MQTT_BROKER_RES_KEY_TOPIC,
    MQTT_UNLOCK_TOPIC,
    MQTT_SET_MACHINE_STATE_TOPIC,
    MQTT_TIMESTAMP_RES_TOPIC,
    MQTT_UPDATE_TOPIC,
    MQTT_NUM_OF_SUB_TOPICS
} mqtt_subscribe_topics_t;

typedef struct {
    char *topic_buf;
    char *topic_name;
} topic_t;

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t mqtt_connection(mqtt_conn_t *conn);
int mqtt_publish(char *data, const mqtt_publish_topics_t topic);
bool mqtt_is_connected();
void mqtt_stop(void);

#ifdef __cplusplus
}
#endif

extern const topic_t all_topics[MQTT_NUM_OF_TOPICS];

#endif // __libmqtt_mqtt_h__
