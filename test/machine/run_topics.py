#!/usr/bin/env python3
"""Check production topic dispatch, maintenance and disabled simulation controls."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = Path(sys.argv[1]).read_text() if len(sys.argv) > 1 else (ROOT / "lib/MQTT/callback.cpp").read_text()
start = source.index('extern "C" void mqtt_callback(')
callback = source[start:source.index("\n}\n", start) + 3]
names = re.findall(r'\.topic_name\s*=\s*"([^"]+)"', (ROOT / "lib/MQTT/mqtt.c").read_text())
PREFIX = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include "ArduinoJson.h"
#include "mqtt.h"
#define FAC_FW 0
#define PROD_FW 1
#define FIRMWARE_RUN PROD_FW
static unsigned actions, simulations;
static bool maintenance;
static char buffers[MQTT_NUM_OF_TOPICS][128];
static bool config_portal_is_active(){ return maintenance; }
static void action_req_topic_(char *data){ actions++; }
static void log_req_topic_(const char *data){}
static void unlock_topic_(const char *data){}
static void timestamp_topic(const char *data){}
static void update_topic(const char *data){}
static void set_software_mode(const char *data){ simulations++; }
enum {WASHING_STATE,DRYER_STATE};
static struct {int state;} software_in[2];
using ArduinoJson::JsonDocument;
using ArduinoJson::DeserializationError;
'''
TABLE = 'const topic_t all_topics[MQTT_NUM_OF_TOPICS] = {\n' + ',\n'.join(
    f'    {{buffers[{i}], const_cast<char *>("{name}")}}' for i, name in enumerate(names)) + '\n};\n'
TEST = r'''
int main(){
    for(int i=0;i<MQTT_NUM_OF_TOPICS;i++)
        snprintf(buffers[i],sizeof(buffers[i]),"laundryctrl-001122334455/%s",all_topics[i].topic_name);
    char data[]="{}";
    mqtt_callback("laundryctrl-001122334455/action/req",data); assert(actions==1);
    mqtt_callback("laundryctrl-001122334455/action/req/extra",data); assert(actions==1);
    mqtt_callback("laundryctrl-001122334455/set/software",data); assert(!simulations);
    char state[]="{\"m\":0,\"s\":1}";
    mqtt_callback("laundryctrl-001122334455/set/machine/state",state); assert(!software_in[0].state);
    maintenance=true;
    mqtt_callback("laundryctrl-001122334455/action/req",data); assert(actions==1);
    puts("PASS: exact action topic, maintenance rejects commands, production cannot simulate current or stages");
}
'''
with tempfile.TemporaryDirectory(prefix="placals-topics-") as directory:
    temp = Path(directory)
    (temp / "esp_err.h").write_text("typedef int esp_err_t;\n")
    (temp / "test.cpp").write_text(PREFIX + TABLE + callback + TEST)
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-Wno-unused-function", "-I", str(temp), "-I", str(ROOT / "lib/MQTT"),
                    "-I", str(ROOT / ".pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src"),
                    str(temp / "test.cpp"), "-o", str(temp / "test")], check=True)
    subprocess.run([str(temp / "test")], check=True)
