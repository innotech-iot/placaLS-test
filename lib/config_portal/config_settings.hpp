#ifndef __libconfig_portal_config_settings_hpp__
#define __libconfig_portal_config_settings_hpp__

#include <ArduinoJson.h>
#include "factory_conf.h"

void config_settings_read(JsonDocument& json, const factory_conf_t *conf);
const char *config_settings_parse(JsonVariantConst json, const factory_conf_t *current, factory_conf_t *conf);

#endif
