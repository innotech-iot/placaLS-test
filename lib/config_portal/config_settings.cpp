#include <string.h>

#include "config_settings.hpp"

#define __config_settings_priv_lib__ static inline

void config_settings_read(JsonDocument& json, const factory_conf_t *conf){
    const wifi_data_t *networks[] = {
        &conf->wifi.network_1, &conf->wifi.network_2,
        &conf->wifi.network_3, &conf->wifi.network_4
    };

    JsonArray wifi = json["wifi"].to<JsonArray>();

    for(int i = 0; i < 4; i++){
        JsonObject net = wifi.add<JsonObject>();
        net["enabled"] = (conf->wifi.net_useds & (1U << i)) != 0;
        net["ssid"] = networks[i]->ssid;
        net["pswd"] = networks[i]->pswd;
    }

    json["current"]["washing"]["operating"] = conf->machines.washing.current_conf.operating;
    json["current"]["washing"]["idle"] = conf->machines.washing.current_conf.idle;
    json["current"]["dryer"]["operating"] = conf->machines.dryer.current_conf.operating;
    json["current"]["dryer"]["idle"] = conf->machines.dryer.current_conf.idle;

    JsonArray timers = json["timers"].to<JsonArray>();

    for(int i = 0; i < MAX_PUMP; i++){
        timers.add(conf->machines.washing.pumps.activation_time[i]);
    }
}

const char *config_settings_parse(JsonVariantConst json, const factory_conf_t *current, factory_conf_t *conf){
    if(!json.is<JsonObjectConst>()){
        return "Configuração inválida.";
    }

    JsonArrayConst wifi = json["wifi"].as<JsonArrayConst>();
    JsonArrayConst timers = json["timers"].as<JsonArrayConst>();

    if(wifi.size() != 4 || timers.size() != MAX_PUMP){
        return "Informe as quatro redes e os sete timers.";
    }

    factory_conf_t candidate = *current;
    wifi_data_t *networks[] = {
        &candidate.wifi.network_1, &candidate.wifi.network_2,
        &candidate.wifi.network_3, &candidate.wifi.network_4
    };
    candidate.wifi.net_useds = 0;

    for(int i = 0; i < 4; i++){
        JsonVariantConst net = wifi[i];

        if(!net["enabled"].is<bool>() || !net["ssid"].is<const char*>() || !net["pswd"].is<const char*>()){
            return "Rede Wi-Fi inválida.";
        }

        JsonString ssid = net["ssid"].as<JsonString>();
        JsonString pswd = net["pswd"].as<JsonString>();

        if(ssid.size() >= sizeof(networks[i]->ssid) || pswd.size() >= sizeof(networks[i]->pswd) ||
           ssid.size() != strlen(ssid.c_str()) || pswd.size() != strlen(pswd.c_str())){
            return "Nome ou senha do Wi-Fi excede o limite permitido.";
        }

        if(net["enabled"].as<bool>()){
            if(!ssid.size()){
                return "Informe o nome de cada rede habilitada.";
            }

            candidate.wifi.net_useds |= 1U << i;
        }

        memcpy(networks[i]->ssid, ssid.c_str(), ssid.size() + 1);
        memcpy(networks[i]->pswd, pswd.c_str(), pswd.size() + 1);
    }

    if(!candidate.wifi.net_useds){
        return "Habilite pelo menos uma rede Wi-Fi.";
    }

    const char *machines[] = { "washing", "dryer" };
    current_t *currents[] = {
        &candidate.machines.washing.current_conf,
        &candidate.machines.dryer.current_conf
    };

    for(int i = 0; i < 2; i++){
        JsonVariantConst machine = json["current"][machines[i]];

        if(!machine["operating"].is<uint32_t>() || !machine["idle"].is<uint32_t>()){
            return "Os limites de corrente devem ser inteiros de 0 a 4294967295.";
        }

        currents[i]->operating = machine["operating"].as<uint32_t>();
        currents[i]->idle = machine["idle"].as<uint32_t>();

        if(currents[i]->operating <= currents[i]->idle){
            return "Operating current must exceed idle current (mA).";
        }
    }

    for(int i = 0; i < MAX_PUMP; i++){
        if(!timers[i].is<uint32_t>()){
            return "Os timers devem ser inteiros de 0 a 4294967295 ms.";
        }

        candidate.machines.washing.pumps.activation_time[i] = timers[i].as<uint32_t>();
    }

    *conf = candidate;
    return NULL;
}
