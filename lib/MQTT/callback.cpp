#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#include "mqtt.h"
#include "aes128.h"
#include "check_broker_file.h"
#include "mbedtls/platform_util.h"
#include "dosing.h"
#include "config_portal.h"
#include "machine.h"
#include "clock.h"
#include "ota.h"
#include "IOs.h"
#include "ArduinoJson.h"

#include "fw_run.h"
#include "factory_conf.h"
#include "macros/macros.h"

#if FIRMWARE_RUN == FAC_FW
#include "fac_run_stage_1.hpp"
#include "fac_run_stage_2.hpp"
#endif

#define __callback_priv_lib__ static inline

#define clear_tx_buf() memset(tx_buf, 0, sizeof(tx_buf))

#define create_json(publish_tx_fn)                              \
    JsonDocument json;                                          \
    DeserializationError error = deserializeJson(json, data);   \
                                                                \
    if(error){                                                  \
        publish_tx_fn;                                          \
        return;                                                 \
    }

typedef enum {
    CB_SEL_WASHING,
    CB_SEL_DRYER,
    CB_SEL_NOTHING
} cb_machine_select_t_;

__callback_priv_lib__ void action_req_topic_(char *data);
__callback_priv_lib__ void log_req_topic_(const char *data);
__callback_priv_lib__ void unlock_topic_(const char *data);
__callback_priv_lib__ void config_pumps_tm_topic(const char *data);
__callback_priv_lib__ void config_current_topic(const char *data);
__callback_priv_lib__ void config_confirm_topic(const char *data);
__callback_priv_lib__ void broker_recv_doc(const char *data, int doc);
__callback_priv_lib__ void set_software_mode(const char *data);
__callback_priv_lib__ void timestamp_topic(const char *data);
__callback_priv_lib__ void update_topic(const char *data);
__callback_priv_lib__ void publish_tx_buf_to_action_topic_(int result);
__callback_priv_lib__ void set_sw_mode_values_from_arrays(JsonDocument& json, const char *key, int start, int end);
__callback_priv_lib__ cb_machine_select_t_ machine_is_valid_(const char *mchstr);

char tx_buf[4096] = { 0 };

extern "C" void mqtt_callback(const char *topic, char *data){
#define __topic_is__(topic_id) \
    (!strcmp(topic, all_topics[topic_id + MQTT_NUM_OF_PUB_TOPICS].topic_buf))

    printf("[MQTT::CB]> Topic: %s\n", topic);

    if(config_portal_is_active()){
        return;
    }

    if(__topic_is__(MQTT_ACTION_REQ_TOPIC)){
        action_req_topic_(data);
        return;
    }

    if(__topic_is__(MQTT_LOG_REQ_TOPIC)){
        log_req_topic_(data);
        return;
    }

    if(__topic_is__(MQTT_UNLOCK_TOPIC)){
        unlock_topic_(data);
        return;
    }

#if FIRMWARE_RUN == FAC_FW

    if(__topic_is__(MQTT_CONFIG_PUMPS_TM_TOPIC)){
        config_pumps_tm_topic(data);
        return;
    }

    if(__topic_is__(MQTT_CONFIG_CURRENT_TOPIC)){
        config_current_topic(data);
        return;
    }

    if(__topic_is__(MQTT_CONFIG_CONFIRM_TOPIC)){
        config_confirm_topic(data);
        return;
    }

    if(__topic_is__(MQTT_BROKER_RES_CA_TOPIC)){
        broker_recv_doc(data, 0);
        return;
    }

    if(__topic_is__(MQTT_BROKER_RES_CERTIFICATE_TOPIC)){
        broker_recv_doc(data, 1);
        return;
    }

    if(__topic_is__(MQTT_BROKER_RES_KEY_TOPIC)){
        broker_recv_doc(data, 2);
        return;
    }

#endif

/* Production operation always uses the physical inputs. */
#if FIRMWARE_RUN == FAC_FW
    if(__topic_is__(MQTT_SET_SOFTWARE_MODE)){
        set_software_mode(data);
        return;
    }
#endif

    if(__topic_is__(MQTT_TIMESTAMP_RES_TOPIC)){
        timestamp_topic(data);
        return;
    }

    if(__topic_is__(MQTT_WASHING_CLEAN_TOPIC)){

    }

    if(__topic_is__(MQTT_UPDATE_TOPIC)){
        update_topic(data);
    }

#if FIRMWARE_RUN == FAC_FW
    if(__topic_is__(MQTT_SET_MACHINE_STATE_TOPIC)){
        JsonDocument json;
        DeserializationError error = deserializeJson(json, data);

        if(error){
            return;
        }

        if(json["m"].as<int>() == 0){
            software_in[WASHING_STATE].state = json["s"].as<int>();
            return;
        }

        software_in[DRYER_STATE].state = json["s"].as<int>();
        return;
    }
#endif

#undef __topic_is__
}

__callback_priv_lib__ void action_req_topic_(char *data){
    typedef enum {
        OK                         = 0,
        ERROR_TO_PARSE_JSON_OBJECT = -1,
        INVALID_COMMAND            = -2,
        MACHINE_IS_BUSY            = -3,
        MACHINE_ALREADY_REQUESTED  = -4,
        MACHINE_IS_LOCKED          = -6,
        MACHINE_STORAGE_ERROR      = -7,
        DOSING_NOT_CONFIGURED      = -9,
        DOSING_NOT_RESPONDING      = -10,
    } result_t_;

    create_json(publish_tx_buf_to_action_topic_((int)ERROR_TO_PARSE_JSON_OBJECT));

    JsonVariant machine_item = json["machine"];

    if(machine_item.isNull() || !machine_item.is<const char*>()){
        publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
        return;
    }

    const char *machine_str = machine_item.as<const char*>();
    cb_machine_select_t_ machine_select = machine_is_valid_(machine_str);

    if(machine_select == CB_SEL_NOTHING){
        publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
        return;
    }

    dosing_state_t dosing = { 0 };

    if(!dosing_get_state(&dosing) || !dosing.paired){
        publish_tx_buf_to_action_topic_((int)DOSING_NOT_CONFIGURED);
        return;
    }

    if(!dosing.report_valid || !dosing.online){
        publish_tx_buf_to_action_topic_((int)DOSING_NOT_RESPONDING);
        return;
    }

    machine_t *machine = machine_select == CB_SEL_WASHING ? &washing : &dryer;

    if(machine->history.locked){
        publish_tx_buf_to_action_topic_((int)MACHINE_IS_LOCKED);
        return;
    }

    if(machine->history.state != MACHINE_FREE || machine->err != MACHINE_SYS_OK ||
       washing.history.state == MACHINE_ERROR || dryer.history.state == MACHINE_ERROR ||
       washing.err != MACHINE_SYS_OK || dryer.err != MACHINE_SYS_OK || !machine_is_free(machine)){
        publish_tx_buf_to_action_topic_((int)MACHINE_IS_BUSY);
        return;
    }

    if(machine_get_request_from_history(machine->select)){
        publish_tx_buf_to_action_topic_((int)MACHINE_ALREADY_REQUESTED);
        return;
    }

    uint8_t coins = 1;
    machine_stage_t req_stages[NUM_OF_STAGES] = {};
    JsonVariant coins_item = json["coins"];

    if(machine_select == CB_SEL_DRYER){
        if(!coins_item.isNull()){
            if(coins_item.is<int>()){
                coins = coins_item.as<int>();

                if(coins < 1){
                    coins = 1;
                }

                else if(coins > 4){
                    coins = 4;
                }
            }
        }
    }

    if(machine_select == CB_SEL_WASHING){
        JsonVariant stages_item = json["stages"];

        if(stages_item.isNull() || !stages_item.is<JsonArray>()){
            publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
            return;
        }

        JsonArray stages = stages_item.as<JsonArray>();

        if(stages.size() != NUM_OF_STAGES){
            publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
            return;
        }

        for(size_t stage_index = 0; stage_index < NUM_OF_STAGES; stage_index++){
            JsonVariant stage_item = stages[stage_index];

            if(stage_item.isNull() || !stage_item.is<JsonObject>()){
                publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                return;
            }

            JsonObject stage = stage_item.as<JsonObject>();

            JsonVariant pumps_item = stage["pumps"];
            JsonVariant timers_item = stage["timers"];

            if(pumps_item.isNull() || timers_item.isNull()){
                publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                return;
            }

            if(!pumps_item.is<JsonArray>() || !timers_item.is<JsonArray>()){
                publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                return;
            }

            JsonArray pumps = pumps_item.as<JsonArray>();
            JsonArray timers = timers_item.as<JsonArray>();

            machine_pumps_num_t pumps_num[MAX_PUMPS_USED_PER_STAGE];
            uint8_t             num_of_re[MAX_PUMPS_USED_PER_STAGE];

            for(int i = 0; i < MAX_PUMPS_USED_PER_STAGE; i++){
                pumps_num[i] = MACHINE_PUMP_N;
                num_of_re[i] = 1;
            }

            if(pumps.size() < 1 || pumps.size() > 7){
                publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                return;
            }

            if(timers.size() != pumps.size()){
                publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                return;
            }

            for(size_t i = 0; i < pumps.size(); i++){
                JsonVariant pump_item = pumps[i];

                if(pump_item.isNull() || !pump_item.is<int>()){
                    publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                    return;
                }

                int pump = pump_item.as<int>();

                if(pump < MACHINE_PUMP_1 || pump > MACHINE_PUMP_7){
                    publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                    return;
                }

                for(size_t j = 0; j < i; j++){
                    int previous_pump = pumps[j].as<int>();

                    if(pump == previous_pump){
                        publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                        return;
                    }
                }

                pumps_num[i] = (machine_pumps_num_t)pump;
            }

            for(size_t i = 0; i < timers.size(); i++){
                JsonVariant timer_item = timers[i];

                if(timer_item.isNull() || !timer_item.is<int>()){
                    publish_tx_buf_to_action_topic_((int)INVALID_COMMAND);
                    return;
                }

                int timer = timer_item.as<int>();
                num_of_re[i] = timer;
            }

            machine_stage_t *stg = &req_stages[stage_index];

            stg->st_pumps.c = pumps.size();

            memset(
                stg->st_pumps.u,
                0,
                sizeof(stg->st_pumps.u)
            );

            memcpy(
                stg->st_pumps.p,
                pumps_num,
                sizeof(pumps_num)
            );

            memcpy(
                stg->st_pumps.r,
                num_of_re,
                sizeof(num_of_re)
            );
        }
    }

    machine_request_t req = {
        .req = 1,
        .coins = coins
    };

    machine_err_t err = machine_submit_request(machine, &req, machine_select == CB_SEL_WASHING ? req_stages : NULL);

    if(err != MACHINE_OK){
        publish_tx_buf_to_action_topic_(err == MACHINE_ERR_INVALID_STATE ? (int)MACHINE_IS_BUSY : (int)MACHINE_STORAGE_ERROR);
        return;
    }

    publish_tx_buf_to_action_topic_((int)OK);
}

__callback_priv_lib__ void log_req_topic_(const char *data){
    
}

__callback_priv_lib__ void unlock_topic_(const char *data){
    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        printf("--- ret 0\n");
        mqtt_publish("{'result': 0}", MQTT_UNLOCK_RES_TOPIC);
        return;
    }

    JsonVariant machine_item = json["machine"];

    if(machine_item.isNull() || !machine_item.is<const char*>()){
        mqtt_publish("{'result': 0}", MQTT_UNLOCK_RES_TOPIC);
        return;
    }

    const char *machine_str = machine_item.as<const char*>();
    cb_machine_select_t_ machine_select = machine_is_valid_(machine_str);

    if(machine_select == CB_SEL_NOTHING){
        mqtt_publish("{'result': 0}", MQTT_UNLOCK_RES_TOPIC);
        return;
    }

    machine_t *machine = machine_select == CB_SEL_WASHING ? &washing : &dryer;
    digital_inputs_num_t in_num = machine == &washing ? DONGLE_WAS : DONGLE_DRY;

    if(!machine->history.locked || !IN_is_activated(in_num, machine->software_mode)){
        mqtt_publish("{'result': 0}", MQTT_UNLOCK_RES_TOPIC);
        return;
    }

    machine_set_locked(machine, false);
    mqtt_publish("{'result': 1}", MQTT_UNLOCK_RES_TOPIC);
}

__callback_priv_lib__ void config_pumps_tm_topic(const char *data){
    printf("from: %s\n\n", all_topics[MQTT_CONFIG_PUMPS_TM_TOPIC + MQTT_NUM_OF_PUB_TOPICS].topic_buf);

    typedef enum {
        ERROR_JS = 0,
        OK_JS    = 1
    } result_t_;

    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        printf("--- ret 0\n");
        mqtt_publish("{'result': 0}", MQTT_CONFIG_PUMPS_TM_RES_TOPIC);
        return;
    }

    JsonVariant timers = json["timers"];

    if(!timers.isNull() && timers.is<JsonArray>()){
        JsonArray arr = timers.as<JsonArray>();

        if(arr.size() == MAX_PUMPS_USED_PER_STAGE){
            for(int i = 0; i < MAX_PUMPS_USED_PER_STAGE; i++){
                if(arr[i].is<uint32_t>()){
                    factory_file.conf.machines.washing.pumps.activation_time[i] = arr[i].as<uint32_t>();
                    continue;
                }

                factory_file.conf.machines.washing.pumps.activation_time[i] = 1000;
            }

#if FIRMWARE_RUN == FAC_FW
            pumps_configured = true;
#endif
            printf("--- ret 1\n");
            mqtt_publish("{'result': 1}", MQTT_CONFIG_PUMPS_TM_RES_TOPIC);
            return;
        }
    }

    printf("--- ret 2\n");
    mqtt_publish("{'result': 0}", MQTT_CONFIG_PUMPS_TM_RES_TOPIC);
}

__callback_priv_lib__ void config_current_topic(const char *data){
    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        mqtt_publish("{'result': 0}", MQTT_CONFIG_CURRENT_RES_TOPIC);
        return;
    }

    const char *names[] = { "washing", "dryer" };
    current_t candidate[2] = {};
    bool supplied[2] = { false, false };

    for(int i = 0; i < 2; i++){
        if(json[names[i]].isNull()){
            continue;
        }

        JsonVariant machine = json[names[i]];

        if(!machine.is<JsonObject>() || !machine["operating"].is<uint32_t>() ||
           !machine["idle"].is<uint32_t>()){
            mqtt_publish("{'result': 0}", MQTT_CONFIG_CURRENT_RES_TOPIC);
            return;
        }

        candidate[i].operating = machine["operating"].as<uint32_t>();
        candidate[i].idle = machine["idle"].as<uint32_t>();

        if(candidate[i].operating <= candidate[i].idle){
            mqtt_publish("{'result': 0}", MQTT_CONFIG_CURRENT_RES_TOPIC);
            return;
        }

        supplied[i] = true;
    }

    if(!supplied[0] && !supplied[1]){
        mqtt_publish("{'result': 0}", MQTT_CONFIG_CURRENT_RES_TOPIC);
        return;
    }

    if(supplied[0]){
        factory_file.conf.machines.washing.current_conf = candidate[0];
#if FIRMWARE_RUN == FAC_FW
        washing_current_configured = true;
#endif
    }

    if(supplied[1]){
        factory_file.conf.machines.dryer.current_conf = candidate[1];
#if FIRMWARE_RUN == FAC_FW
        dryer_current_configured = true;
#endif
    }

    mqtt_publish("{'result': 1}", MQTT_CONFIG_CURRENT_RES_TOPIC);
}

__callback_priv_lib__ void config_pulse_topic(const char *data){
    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        mqtt_publish("{'result': 0}", MQTT_CONFIG_PULSE_RES_TOPIC);
        return;
    }

    JsonVariant washing = json["washing"];

    if(!washing.isNull() && washing.is<uint32_t>()){
        factory_file.conf.machines.washing.insert_coin_conf.pulse_ms.high =
            washing.as<uint32_t>();

#if FIRMWARE_RUN == FAC_FW
        washing_insert_coin_configured = true;
#endif
    }

    JsonVariant dryer = json["dryer"];

    if(!dryer.isNull() && dryer.is<JsonObject>()){
        if(!dryer["high"].isNull() && dryer["high"].is<uint32_t>()){
            if(!dryer["low"].isNull() && dryer["low"].is<uint32_t>()){
                factory_file.conf.machines.dryer.insert_coin_conf.pulse_ms.high =
                    dryer["high"].as<uint32_t>();

                factory_file.conf.machines.dryer.insert_coin_conf.pulse_ms.low =
                    dryer["low"].as<uint32_t>();

#if FIRMWARE_RUN == FAC_FW
                dryer_insert_coin_configured = true;
#endif
            }
        }
    }

#if FIRMWARE_RUN == FAC_FW
    if(washing_insert_coin_configured || dryer_insert_coin_configured){
        mqtt_publish("{'result': 1}", MQTT_CONFIG_PULSE_RES_TOPIC);
    }

    else {
        mqtt_publish("{'result': 0}", MQTT_CONFIG_PULSE_RES_TOPIC);
    }
#endif
}

#if FIRMWARE_RUN == FAC_FW

__callback_priv_lib__ void config_confirm_topic(const char *data){
    if(
        pumps_configured && dryer_current_configured &&
        washing_current_configured && dryer_insert_coin_configured &&
        washing_insert_coin_configured
    ){
        factory_file.stage = FACTORY_STAGE_2;

        if(!factory_file_save()){
            factory_file.stage = FACTORY_STAGE_1;
            mqtt_publish("{'result': 0}", MQTT_CONFIG_CONFIRM_RES_TOPIC);
            return;
        }

        mqtt_publish("{'result': 1}", MQTT_CONFIG_CONFIRM_RES_TOPIC);
        __delay__(200);

        ESP.restart();
    }
}

__callback_priv_lib__ void broker_recv_doc(const char *data, int doc){
    if(doc < 0 || doc > 2){
        return;
    }

    static const char *docs[] = { "ca.pem", "certificate.pem", "private.key" };
    bool *flags[] = { &ca_recv, &cert_recv, &key_recv };
    bool *flag = flags[doc];

    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        printf("ret 0\n");
        return;
    }

    JsonVariant result = json["result"];

    if(result.isNull() || !result.is<int>() || !result.as<int>()){
        printf("ret 1\n");
        return;
    }

    JsonVariant document = json["document"];

    if(!document.is<const char*>()){
        return;
    }

    JsonString value = document.as<JsonString>();
    const char *file_data = value.c_str();
    size_t len = value.size();

    if(!len || len >= AES128_DOCUMENT_SZ || strlen(file_data) != len ||
       (doc == 2 ? !is_valid_private_key(file_data) : !is_valid_certificate(file_data))){
        printf("[MQTT]> Invalid broker document\n");
        return;
    }

    /* The counterpart may arrive first; require a matching pair when both exist. */
    if((doc == 1 && key_recv) || (doc == 2 && cert_recv)){
        static char counterpart[AES128_DOCUMENT_SZ] = { 0 };
        const char *other_path = doc == 1 ? "/lfs/broker/private.key" : "/lfs/broker/certificate.pem";
        esp_err_t err = aes128_load_file(other_path, counterpart, sizeof(counterpart));
        bool matches = !err && (doc == 1 ? is_valid_certificate_key_pair(file_data, counterpart) :
                                                         is_valid_certificate_key_pair(counterpart, file_data));
        mbedtls_platform_zeroize(counterpart, sizeof(counterpart));

        if(err){
            *(doc == 1 ? &key_recv : &cert_recv) = false;
        }

        if(!matches){
            printf("[MQTT]> Broker certificate/key pair rejected\n");
            return;
        }
    }

    char path[64] = { 0 };
    char temp_path[64] = { 0 };
    snprintf(path, sizeof(path), "/lfs/broker/%s", docs[doc]);
    snprintf(temp_path, sizeof(temp_path), "/lfs/broker/%s.tmp", docs[doc]);

    if(mkdir("/lfs/broker", 0777) != 0 && errno != EEXIST){
        return;
    }

    esp_err_t err = aes128_save_file(temp_path, file_data, len);

    if(err || rename(temp_path, path)){
        remove(temp_path);
        err = err ? err : ESP_FAIL;
        printf("[MQTT]> Broker file save error: %s\n", esp_err_to_name(err));
        return;
    }

    *flag = true;
}

#endif

__callback_priv_lib__ void set_software_mode(const char *data){
    create_json(((void)0));
    JsonVariant machine_item = json["machine"];

    if(machine_item.isNull() || !machine_item.is<const char*>()){
        json.clear();
        return;
    }

    const char *machine_str = machine_item.as<const char*>();
    cb_machine_select_t_ machine_select = machine_is_valid_(machine_str);

    if(machine_select == CB_SEL_NOTHING){
        json.clear();
        return;
    }

    machine_t *machine = machine_select == CB_SEL_WASHING ? &washing : &dryer;
    machine_history_t history = machine_history(machine);

    if(history.state == MACHINE_BUSY && !machine->software_mode){
        json.clear();
        return;
    }

    if(json["software-mode"].is<int>()){
        bool software_mode = (bool)json["software-mode"].as<int>();

        if(!software_mode){
            machine->software_mode = false;

            if(history.state == MACHINE_BUSY){
                machine_set_state(machine, MACHINE_FREE);
            }

            json.clear();
            return;
        }

        machine->software_mode = 1;
        set_sw_mode_values_from_arrays(json, "stages", STAGE_1, STAGE_4);
        set_sw_mode_values_from_arrays(json, "dongles", DONGLE_WAS, DONGLE_DRY);
    }

    json.clear();
}

__callback_priv_lib__ void timestamp_topic(const char *data){
    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        return;
    }

    if(!json["timestamp"].isNull() && json["timestamp"].is<uint32_t>()){
        clock_sync(json["timestamp"].as<uint32_t>());
    }
}

__callback_priv_lib__ void update_topic(const char *data){
    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        return;
    }

    if(!json["url"].isNull() && json["url"].is<const char*>()){
        const char *url = json["url"].as<const char*>();
        ota_start(url);
    }
}

__callback_priv_lib__ void washing_clean_topic(const char *data){
    JsonDocument json;
    DeserializationError error = deserializeJson(json, data);

    if(error){
        return;
    }

    if(!washing_is_free()){
        return;
    }


}

__callback_priv_lib__ void set_sw_mode_values_from_arrays(JsonDocument& json, const char *key, int start, int end){
    if(json[key].is<JsonArray>()){
        JsonArray array = json[key].as<JsonArray>();

        if(array.size() == (end - start + 1)){
            for(int i = start; i <= end; i++){
                if(array[i].is<int>()){
                    software_in[(digital_inputs_num_t)i].state =
                        array[i].as<int>() ? true : false;
                }
            }
        }
    }
}

__callback_priv_lib__ void publish_tx_buf_to_action_topic_(int result){
    memset(tx_buf, 0, sizeof(tx_buf));
    sprintf(tx_buf, "{'result': %d}", result);
    mqtt_publish(tx_buf, MQTT_ACTION_RES_TOPIC);
}

__callback_priv_lib__ void publish_tx_buf_to_cfpt_topic(int result){
    memset(tx_buf, 0, sizeof(tx_buf));
    sprintf(tx_buf, "{'result': %d}", result);
    mqtt_publish(tx_buf, MQTT_CONFIG_PUMPS_TM_RES_TOPIC);
}

__callback_priv_lib__ cb_machine_select_t_ machine_is_valid_(const char *mchstr){
    size_t mchlen = strlen(mchstr);
    size_t washlen = sizeof("washing") - 1;
    size_t dryerlen = sizeof("dryer") - 1;

    if(mchlen != washlen && mchlen != dryerlen){
        return CB_SEL_NOTHING;
    }

    if(mchlen == washlen && !strncmp(mchstr, "washing", washlen)){
        return CB_SEL_WASHING;
    }

    if(mchlen == dryerlen && !strncmp(mchstr, "dryer", dryerlen)){
        return CB_SEL_DRYER;
    }

    return CB_SEL_NOTHING;
}

/*

mosquitto_pub -h localhost -p 1883 -t 'laundryctrl-14C19F4429B4/set/software' -m '{"machine":"dryer","software-mode":1,"stages":[1,0,1,0],"dongles":[1,0]}'
mosquitto_pub -h localhost -p 1883 -t 'laundryctrl-14C19F4429B4/set/machine/state' -m '{"m": 0, "s": 1}'

*/

#undef clear_tx_buf
