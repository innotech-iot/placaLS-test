#include <stdio.h>
#include <stdlib.h>

#include "mqtt.h"
#include "mqtt_client.h"
#include "callback.h"
#include "macros/macros.h"

#include "aes128.h"
#include "check_broker_file.h"
#include "mbedtls/platform_util.h"
#include "fw_run.h"

#if FIRMWARE_RUN == FAC_FW
#define FACTORY_MODE
#endif

#define GENERIC_ID "laundryctrl-AABBCCDDEEFF/"

#define TOPIC_NAME_LEN(NAME) sizeof(GENERIC_ID NAME)

#define FS_ERROR_OR_FILE_NOT_FOUND (-1)

#define MQTT_BROKER_FILES_SZ AES128_DOCUMENT_SZ

#define __mqtt_priv_lib__ static inline

#ifdef FACTORY_MODE

extern const uint8_t ca_pem_start[] asm("_binary_broker_ca_pem_start");
extern const uint8_t ca_pem_end[]   asm("_binary_broker_ca_pem_end");

extern const uint8_t esp_test_01_key_start[] asm("_binary_broker_esp_teste_01_key_start");
extern const uint8_t esp_test_01_key_end[]   asm("_binary_broker_esp_teste_01_key_end");

extern const uint8_t esp_test_01_pem_start[] asm("_binary_broker_esp_teste_01_pem_start");
extern const uint8_t esp_test_01_pem_end[]   asm("_binary_broker_esp_teste_01_pem_end");

#endif

esp_mqtt_client_handle_t mqtt = NULL;

char topic_buf[128] = __empty_mem__;
char data_buf[MQTT_BUFFER_SIZE + 1] = __empty_mem__;
static size_t data_received = 0;
static size_t data_expected = 0;

/** ---------------------------------- Publish topics ---------------------------------- */
char topic_action_res[TOPIC_NAME_LEN("action/res")]                          = __empty_mem__;
char topic_log_res[TOPIC_NAME_LEN("log/res")]                                = __empty_mem__;
char topic_status[TOPIC_NAME_LEN("status")]                                  = __empty_mem__;
char topic_lwt[TOPIC_NAME_LEN("lwt")]                                        = __empty_mem__;
char topic_config_pumps_tm_res[TOPIC_NAME_LEN("config/pumps/timers/result")] = __empty_mem__;
char topic_config_current_res[TOPIC_NAME_LEN("config/current/result")]       = __empty_mem__;
char topic_config_pulse_res[TOPIC_NAME_LEN("config/current/result")]         = __empty_mem__;
char topic_config_confirm_res[TOPIC_NAME_LEN("config/confirm/result")]       = __empty_mem__;
char topic_broker_req_ca[TOPIC_NAME_LEN("broker/req/ca")]                    = __empty_mem__;
char topic_broker_req_cert[TOPIC_NAME_LEN("broker/req/certificate")]         = __empty_mem__;
char topic_broker_req_key[TOPIC_NAME_LEN("broker/req/key")]                  = __empty_mem__;
char topic_broker_register_res[TOPIC_NAME_LEN("broker/register/result")]     = __empty_mem__;
char topic_installation[TOPIC_NAME_LEN("installation/status")]               = __empty_mem__;
char topic_unlock_res[TOPIC_NAME_LEN("unlock/result")]                       = __empty_mem__;
char topic_timestamp_req[TOPIC_NAME_LEN("time/req")]                         = __empty_mem__;

/** ---------------------------------- Subscribe topics ---------------------------------- */
char topic_action_req[TOPIC_NAME_LEN("action/req")]                  = __empty_mem__;
char topic_log_req[TOPIC_NAME_LEN("log/req")]                        = __empty_mem__;
char topic_wash_clean[TOPIC_NAME_LEN("washing/clean")]               = __empty_mem__;
char topic_debug[TOPIC_NAME_LEN("debug")]                            = __empty_mem__;
char topic_set_sw_mode[TOPIC_NAME_LEN("set/software")]               = __empty_mem__;
char topic_config_pumps_tm[TOPIC_NAME_LEN("config/pumps/timers")]    = __empty_mem__;
char topic_config_current[TOPIC_NAME_LEN("config/current")]          = __empty_mem__;
char topic_config_pulse[TOPIC_NAME_LEN("config/current")]            = __empty_mem__;
char topic_config_confirm[TOPIC_NAME_LEN("config/confirm")]          = __empty_mem__;
char topic_broker_res_ca[TOPIC_NAME_LEN("broker/res/ca")]            = __empty_mem__;
char topic_broker_res_cert[TOPIC_NAME_LEN("broker/res/certificate")] = __empty_mem__;
char topic_broker_res_key[TOPIC_NAME_LEN("broker/res/key")]          = __empty_mem__;
char topic_unlock[TOPIC_NAME_LEN("unlock")]                          = __empty_mem__;
char topic_set_machine_state[TOPIC_NAME_LEN("set/machine/state")]    = __empty_mem__;
char topic_timestamp_res[TOPIC_NAME_LEN("time/res")]                 = __empty_mem__;
char topic_update[TOPIC_NAME_LEN("update")]                          = __empty_mem__;

const topic_t all_topics[MQTT_NUM_OF_TOPICS] = {
/** ---------------------------------- Publish topics ---------------------------------- */
    { .topic_buf = topic_action_res,          .topic_name = "action/res"                 },
    { .topic_buf = topic_log_res,             .topic_name = "log/res"                    },
    { .topic_buf = topic_status,              .topic_name = "status"                     },
    { .topic_buf = topic_lwt,                 .topic_name = "lwt"                        },
    { .topic_buf = topic_config_pumps_tm_res, .topic_name = "config/pumps/timers/result" },
    { .topic_buf = topic_config_current_res,  .topic_name = "config/current/result"      },
    { .topic_buf = topic_config_pulse_res,    .topic_name = "config/pulse/result"        },
    { .topic_buf = topic_config_confirm_res,  .topic_name = "config/confirm/result"      },
    { .topic_buf = topic_broker_req_ca,       .topic_name = "broker/req/ca"              },
    { .topic_buf = topic_broker_req_cert,     .topic_name = "broker/req/certificate"     },
    { .topic_buf = topic_broker_req_key,      .topic_name = "broker/req/key"             },
    { .topic_buf = topic_broker_register_res, .topic_name = "broker/register/result"     },
    { .topic_buf = topic_installation,        .topic_name = "installation/status"        },
    { .topic_buf = topic_unlock_res,          .topic_name = "unlock/result"              },
    { .topic_buf = topic_timestamp_req,       .topic_name = "time/req"                   },

/** ---------------------------------- Subscribe topics ---------------------------------- */
    { .topic_buf = topic_action_req,        .topic_name = "action/req"             },
    { .topic_buf = topic_log_req,           .topic_name = "log/req"                },
    { .topic_buf = topic_wash_clean,        .topic_name = "washing/clean"          },
    { .topic_buf = topic_debug,             .topic_name = "debug"                  },
    { .topic_buf = topic_set_sw_mode,       .topic_name = "set/software"           },
    { .topic_buf = topic_config_pumps_tm,   .topic_name = "config/pumps/timers"    },
    { .topic_buf = topic_config_current,    .topic_name = "config/current"         },
    { .topic_buf = topic_config_pulse,      .topic_name = "config/pulse"           },
    { .topic_buf = topic_config_confirm,    .topic_name = "config/confirm"         },
    { .topic_buf = topic_broker_res_ca,     .topic_name = "broker/res/ca"          },
    { .topic_buf = topic_broker_res_cert,   .topic_name = "broker/res/certificate" },
    { .topic_buf = topic_broker_res_key,    .topic_name = "broker/res/key"         },
    { .topic_buf = topic_unlock,            .topic_name = "unlock"                 },
    { .topic_buf = topic_set_machine_state, .topic_name = "set/machine/state"      },
    { .topic_buf = topic_timestamp_res,     .topic_name = "time/res"               },
    { .topic_buf = topic_update,            .topic_name = "update"                 },
};

char *sub_topics[] = { 
    topic_action_req,      topic_log_req,
    topic_wash_clean,      topic_debug,
    topic_set_sw_mode,     topic_config_pumps_tm,
    topic_config_current,  topic_config_pulse, 
    topic_config_confirm,  topic_broker_res_ca,
    topic_broker_res_cert, topic_broker_res_key,
    topic_unlock,          topic_set_machine_state,
    topic_timestamp_res,   topic_update
};

uint8_t connected = 0;

__mqtt_priv_lib__ void start_topics_(const char *id);
__mqtt_priv_lib__ int load_broker_file_(char *fbuf, size_t fbuf_sz, const char *fname);
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data);

#ifdef FACTORY_MODE
__mqtt_priv_lib__ bool load_embedded_document_(char *buffer, size_t size, const uint8_t *start, const uint8_t *end){
    size_t len = (size_t)(end - start);

    if(len && !start[len - 1]){
        len--;
    }

    if(!len || len >= size || memchr(start, '\0', len)){
        return false;
    }

    memcpy(buffer, start, len);
    buffer[len] = '\0';
    return true;
}
#endif

esp_err_t mqtt_connection(mqtt_conn_t *conn){
    if(!conn || !conn->uri || !conn->client_id){
        return ESP_ERR_INVALID_ARG;
    }

    if(mqtt){
        return ESP_OK;
    }

    start_topics_(conn->client_id);

#ifdef FACTORY_MODE
    bool tls_enable = true;
#else
    bool tls_enable = conn->ca_path != NULL;
#endif

    static char ca[MQTT_BROKER_FILES_SZ] = "", 
    cert[MQTT_BROKER_FILES_SZ]           = "", 
    pkey[MQTT_BROKER_FILES_SZ]           = "";

    mbedtls_platform_zeroize(pkey, sizeof(pkey));

#ifndef FACTORY_MODE

    if(tls_enable){
        if(!conn->cert_path || !conn->pkey_path){
            return ESP_ERR_INVALID_ARG;
        }

        if(load_broker_file_(ca, MQTT_BROKER_FILES_SZ, conn->ca_path) <= 0){
            return ESP_ERR_NOT_FOUND;
        }

        if(load_broker_file_(cert, MQTT_BROKER_FILES_SZ, conn->cert_path) <= 0){
            return ESP_ERR_NOT_FOUND;
        }

        if(load_broker_file_(pkey, MQTT_BROKER_FILES_SZ, conn->pkey_path) <= 0){
            return ESP_ERR_NOT_FOUND;
        }
    }

#else

    /* embed_files stores exact bytes, without a guaranteed NUL terminator. */
    if(!load_embedded_document_(ca, sizeof(ca), ca_pem_start, ca_pem_end) ||
       !load_embedded_document_(cert, sizeof(cert), esp_test_01_pem_start, esp_test_01_pem_end) ||
       !load_embedded_document_(pkey, sizeof(pkey), esp_test_01_key_start, esp_test_01_key_end)){
        mbedtls_platform_zeroize(pkey, sizeof(pkey));
        return ESP_ERR_INVALID_SIZE;
    }
    
#endif

    if(tls_enable && (!is_valid_certificate(ca) || !is_valid_certificate(cert) ||
       !is_valid_private_key(pkey) || !is_valid_certificate_key_pair(cert, pkey))){
        printf("[MQTT]> Invalid TLS credentials\n");
        mbedtls_platform_zeroize(pkey, sizeof(pkey));
        return ESP_ERR_INVALID_RESPONSE;
    }

    esp_mqtt_client_config_t conf = { 0 };
    conf.broker.address.uri = conn->uri;

    if(tls_enable){
        conf.broker.verification.certificate = ca;
        conf.broker.verification.certificate_len = strlen(ca) + 1;
        conf.credentials.authentication.certificate = cert;
        conf.credentials.authentication.certificate_len = strlen(cert) + 1;
        conf.credentials.authentication.key = pkey;
        conf.credentials.authentication.key_len = strlen(pkey) + 1;
    }

    conf.credentials.client_id = conn->client_id;

    conf.buffer.size = MQTT_BUFFER_SIZE;

    conf.task.priority = 2;
    conf.task.stack_size = 8192;

    conf.session.keepalive = 60;
    conf.session.last_will.msg = "{\"status\": \"disconnected\"}";
    conf.session.last_will.msg_len = sizeof("{\"status\": \"disconnected\"}");
    conf.session.last_will.qos = 0;

    mqtt = esp_mqtt_client_init(&conf);

    if(!mqtt){
        return ESP_ERR_INVALID_RESPONSE;
    }

    esp_err_t err = esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);

    if(err){
        esp_mqtt_client_destroy(mqtt);
        mqtt = NULL;
        return err;
    }

    err = esp_mqtt_client_start(mqtt);

    if(err){
        esp_mqtt_client_destroy(mqtt);
        mqtt = NULL;
    }

    return err;
}

char buffer_copy[4096] = { 0 };

int mqtt_publish(char *data, const mqtt_publish_topics_t topic){
    if(!connected){
        return -1;
    }

    printf("\n\n\ndata: %s\n\n\n", data);
    printf("topic: %s\n\n\n", all_topics[topic].topic_buf);

    __atrstr__(buffer_copy, =, data);

    int len = strlen(buffer_copy);

    for(int i = 0; i < len; i++){
        if(buffer_copy[i] == '\''){
            buffer_copy[i] = '"';
        }
    }

    return esp_mqtt_client_publish(mqtt, all_topics[topic].topic_buf, buffer_copy, len, 0, 0);
}

bool mqtt_is_connected(){
    return connected;
}

void mqtt_stop(void){
    if(mqtt){
        esp_mqtt_client_stop(mqtt);
    }

    connected = 0;
}

__mqtt_priv_lib__ void start_topics_(const char *id){
    int ntopics = MQTT_NUM_OF_TOPICS;

    for(int i = 0; i < ntopics; i++){
        sprintf(
            all_topics[i].topic_buf, 
            "%s/%s", id,
            all_topics[i].topic_name
        );
    }
}

__mqtt_priv_lib__ int load_broker_file_(char *fbuf, size_t fbuf_sz, const char *fname){
    esp_err_t err = aes128_load_file(fname, fbuf, fbuf_sz);

    if(err){
        printf("[MQTT]> Broker file error: %s\n", esp_err_to_name(err));
        return FS_ERROR_OR_FILE_NOT_FOUND;
    }

    return (int)strlen(fbuf);
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data){
    esp_mqtt_event_t *event = event_data;

    switch((esp_mqtt_event_id_t)event_id){
        case MQTT_EVENT_CONNECTED:
            printf("[MQTT]> Connected\n");
            connected = 1;
            int nsub_topics = sizeof(sub_topics) / sizeof(char*);

            for(int i = 0; i < nsub_topics; i++){
                printf("subscribe in topic: %s\n", sub_topics[i]);
                esp_mqtt_client_subscribe_single(mqtt, sub_topics[i], 0);
            }

            __delay__(100);
            mqtt_publish("{}", MQTT_TIMESTAMP_REQ_TOPIC);

            break;

        case MQTT_EVENT_DISCONNECTED:
            printf("[MQTT]> Disconnected\n");
            connected = 0;
            data_received = 0;
            data_expected = 0;
            break;

        case MQTT_EVENT_DATA:
            if(event->current_data_offset < 0 || event->data_len <= 0 || !event->data ||
               event->total_data_len <= 0 || event->total_data_len > MQTT_BUFFER_SIZE){
                data_received = 0;
                data_expected = 0;
                break;
            }

            if(!event->current_data_offset){
                data_received = 0;
                data_expected = 0;

                if(!event->topic || event->topic_len <= 0 || (size_t)event->topic_len >= sizeof(topic_buf)){
                    break;
                }

                memcpy(topic_buf, event->topic, event->topic_len);
                topic_buf[event->topic_len] = '\0';
                data_expected = event->total_data_len;
            }

            if(data_expected != (size_t)event->total_data_len ||
               data_received != (size_t)event->current_data_offset ||
               (size_t)event->data_len > data_expected - data_received){
                data_received = 0;
                data_expected = 0;
                break;
            }

            memcpy(data_buf + data_received, event->data, event->data_len);
            data_received += event->data_len;

            if(data_received != data_expected){
                break;
            }

            data_buf[data_received] = '\0';
            bool embedded_nul = memchr(data_buf, '\0', data_received) != NULL;
            data_received = 0;
            data_expected = 0;

            if(!embedded_nul){
                mqtt_callback(topic_buf, data_buf);
            }

            break;

        case MQTT_EVENT_ERROR:
            printf("[MQTT]> Error\n");
            break;

        default:
            break;
    }
}
