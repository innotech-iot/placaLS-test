#!/usr/bin/env python3
"""Check real factory MQTT current validation without changing stored settings."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / "lib/MQTT/callback.cpp").read_text()
start = source.index('__callback_priv_lib__ void config_current_topic(const char *data){')
function = source[start:source.index("\n}\n", start) + 3]
TEST = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include "ArduinoJson.h"
#include "factory_conf.h"
#define __callback_priv_lib__ static inline
#define FIRMWARE_RUN 0
#define FAC_FW 0
#define MQTT_CONFIG_CURRENT_RES_TOPIC 0
factory_file_t factory_file = {};
bool washing_current_configured, dryer_current_configured;
static int result;
static int mqtt_publish(const char *data, int topic){
    result = strstr(data, ": 1") ? 1 : 0;
    return 1;
}
'''
MAIN = r'''
int main(){
    config_current_topic(R"({"washing":{"operating":1200,"idle":100}})");
    assert(result == 1 && washing_current_configured && !dryer_current_configured);
    assert(factory_file.conf.machines.washing.current_conf.operating == 1200);
    factory_file_t before = factory_file;
    const char *invalid[] = {
        "{", "{}", R"({"washing":{"operating":-1,"idle":0}})",
        R"({"washing":{"operating":100,"idle":100}})",
        R"({"dryer":{"operating":100,"idle":200}})",
        R"({"washing":{"operating":4294967296,"idle":0}})",
        R"({"washing":{"operating":1.5,"idle":0}})",
        R"({"washing":{"operating":2000,"idle":50},"dryer":{"operating":0,"idle":0}})"
    };
    for(const char *data : invalid){
        config_current_topic(data);
        assert(result == 0 && !memcmp(&before, &factory_file, sizeof(before)));
    }
    config_current_topic(R"({"dryer":{"operating":4294967295,"idle":0}})");
    assert(result == 1 && dryer_current_configured);
    assert(factory_file.conf.machines.dryer.current_conf.operating == UINT32_MAX);
    puts("PASS: factory current configuration in mA, unsigned bounds, threshold ordering, partial updates and rejection without mutations");
}
'''
with tempfile.TemporaryDirectory(prefix="placals-sct013-factory-") as directory:
    temp = Path(directory)
    (temp / "esp_wifi.h").write_text('#include <stdint.h>\n#define MAX_SSID_LEN 32\n#define MAX_PASSPHRASE_LEN 64\n')
    (temp / "test.cpp").write_text(TEST + function + MAIN)
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-I", str(temp), "-I", str(ROOT / "lib/factory_data"),
                    "-I", str(ROOT / ".pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src"),
                    str(temp / "test.cpp"), "-o", str(temp / "test")], check=True)
    subprocess.run([str(temp / "test")], check=True)
