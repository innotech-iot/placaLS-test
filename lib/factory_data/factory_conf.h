#ifndef __libfactory_conf_factory_conf_h__
#define __libfactory_conf_factory_conf_h__

#include "esp_wifi.h"

#define FACTORY_CONF_MAGIC   0x20771984
#define FACTORY_CONF_VERSION 1

#define MAX_MQTT_HOSTNAME_LEN 128
#define MAX_PUMP              7

typedef enum {
    FACTORY_STAGE_0, /** No Wi-Fi/Broker save */
    FACTORY_STAGE_1, /** Configure device */
    FACTORY_STAGE_2, /** Register device in broker */
    FACTORY_STAGE_3, /** Download production firmware */
    FACTORY_STAGE_4
} factory_stage_t;

typedef struct {
    char ssid[MAX_SSID_LEN + 1];
    char pswd[MAX_PASSPHRASE_LEN + 1];
} wifi_data_t;

typedef struct {
    struct {
        uint32_t high;
        uint32_t low;
    } pulse_ms;
} insert_coin_t;

typedef struct {
    /** RMS current thresholds in milliamperes; operating must exceed idle. */
    uint32_t operating;
    uint32_t idle;
} current_t;

typedef struct {
    struct {
        wifi_data_t network_1;
        wifi_data_t network_2;
        wifi_data_t network_3;
        wifi_data_t network_4;
        uint8_t     net_useds; /** Bitmap to check which networks are used */
    } wifi;

    struct {
        char     hostname[MAX_MQTT_HOSTNAME_LEN + 1];
        uint16_t port;

        /** 
         * If this field is equal to 1, the factory firmware will not request
         * certificates from the broker 
         */
        uint8_t has_tls;
    } broker;

    struct {
        struct {
            struct {
                int64_t activation_time[MAX_PUMP];
            } pumps;

            insert_coin_t insert_coin_conf;
            current_t current_conf;
        } washing;

        struct {
            insert_coin_t insert_coin_conf;
            current_t current_conf;
        } dryer;
    } machines;
} factory_conf_t;

typedef struct {
    factory_stage_t stage;
    uint32_t        magic;
    uint32_t        version;
    factory_conf_t  conf;
} factory_file_t;

#ifdef __cplusplus
extern "C" {
#endif

bool factory_file_save(void);
bool factory_file_save_copy(const factory_file_t *file);
bool factory_file_load(void);

#ifdef __cplusplus
}
#endif

extern factory_file_t factory_file;

#endif // __libfactory_conf_factory_conf_h__
