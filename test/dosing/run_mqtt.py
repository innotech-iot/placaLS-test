#!/usr/bin/env python3
"""Run actual MQTT action/report functions with ArduinoJson and mocked hardware."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
callback = (ROOT / "lib/MQTT/callback.cpp").read_text()
services = (ROOT / "lib/MQTT/mqtt_services.c").read_text()


def function(source, marker):
    start = source.index(marker)
    end = source.index("\n}\n", start) + 3
    return source[start:end]


PREFIX = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cinttypes>
#include <string>
#include "ArduinoJson.h"
#include "machine.h"
#include "dosing.h"

#define __callback_priv_lib__ static inline
#define mqtt_services_priv_lib__ static inline
#define __mqtt_services_lock__(monitor) ((void)(monitor))
#define __mqtt_services_unlock__(monitor) ((void)(monitor))
#define __rstmem__(ptr, len) memset(ptr, 0, len)
#define __atrstr__(dst, op, src) strcpy(dst, src)
#define __empty_mem__ { 0 }
#define MAX_PASSPHRASE_LEN 64
#define WIFI_IF_STA 0
#define MQTT_ACTION_RES_TOPIC 0
#define MQTT_STATUS_TOPIC 1
using std::isfinite;

machine_t washing = {}, dryer = {};
static dosing_state_t dosing_state;
static bool dosing_available;
static bool physical_free = true;
static bool storage_fails;
static int requests, published_topic, action_result;
static std::string published;
char tx_buf[4096], report_buf[4096];
struct { int unused; } mqtt_monitor;
typedef enum { CB_SEL_WASHING, CB_SEL_DRYER, CB_SEL_NOTHING } cb_machine_select_t_;
enum { WASHING_STATE, DRYER_STATE, STAGE_1, STAGE_2, STAGE_3, STAGE_4, DONGLE_WAS, DONGLE_DRY };
enum { MCP_GPIO_NUM_0x0, MCP_GPIO_NUM_0x1, MCP_GPIO_NUM_0x2, MCP_GPIO_NUM_0x3, MCP_GPIO_NUM_0x4, MCP_GPIO_NUM_0x5, MCP_GPIO_NUM_0x6 };
static int mcp;
struct wifi_ap_record_t { char ssid[33]; int rssi; };
struct wifi_config_t { struct { char password[65]; } sta; };
static int esp_wifi_sta_get_ap_info(wifi_ap_record_t *info){ strcpy(info->ssid, "test-net"); info->rssi = -42; return ESP_OK; }
static int esp_wifi_get_config(int iface, wifi_config_t *config){ strcpy(config->sta.password, "test-pass"); return ESP_OK; }
static bool IN_is_activated(int pin, bool software){ return false; }
static bool mcp_read_gpiox_state(int *device, int pin){ return true; }
static unsigned clock_now(){ return 123456; }
bool dosing_get_state(dosing_state_t *state){ *state = dosing_state; return dosing_available; }
bool machine_is_free(machine_t *machine){ return physical_free; }
machine_bool_t machine_get_request_from_history(machine_select_t select){ return (select == MACHINE_WASHING ? washing : dryer).history.request.req; }
machine_err_t machine_set_request(machine_select_t select, machine_request_t *req){
    requests++; (select == MACHINE_WASHING ? washing : dryer).history.request = *req; return MACHINE_OK;
}
machine_err_t machine_submit_request(machine_t *machine,machine_request_t *req,const machine_stage_t *stages){
    if(storage_fails) return MACHINE_ERR_SAVE_HISTORY;
    if(stages) memcpy(machine->history.stage,stages,sizeof(machine->history.stage));
    return machine_set_request(machine->select,req);
}
static int mqtt_publish(char *data, int topic){
    published = data;
    for(char& c : published) if(c == '\'') c = '"';
    JsonDocument json;
    assert(!deserializeJson(json, published));
    published_topic = topic;
    if(topic == MQTT_ACTION_RES_TOPIC) action_result = json["result"].as<int>();
    return 1;
}
__callback_priv_lib__ void publish_tx_buf_to_action_topic_(int result);
__callback_priv_lib__ cb_machine_select_t_ machine_is_valid_(const char *name);
'''
TEST = r'''
static void reset_machines(){
    washing = {}; dryer = {};
    washing.select = MACHINE_WASHING; dryer.select = MACHINE_DRYER;
}
static void action(const char *payload, int expected){
    char buf[2048]; strcpy(buf, payload);
    int before = requests;
    machine_history_t previous = washing.history;
    action_req_topic_(buf);
    assert(published_topic == MQTT_ACTION_RES_TOPIC && action_result == expected);
    assert(requests == before + (expected == 0 ? 1 : 0));
    if(expected) assert(!memcmp(&washing.history, &previous, sizeof(previous)));
}
static JsonDocument status(){
    assert(monitor_publish_report());
    assert(published_topic == MQTT_STATUS_TOPIC && published.size() < sizeof(report_buf));
    JsonDocument json; assert(!deserializeJson(json, published));
    assert(json["firmware-version"] == "0.0.1");
    assert(json["peripherals"]["aux-board"].isNull());
    return json;
}
int main(){
    reset_machines();
    const char *dry = R"({"machine":"dryer","coins":3})";
    const char *wash = R"({"machine":"washing","stages":[{"pumps":[1],"timers":[2]},{"pumps":[2],"timers":[3]},{"pumps":[3],"timers":[4]},{"pumps":[4],"timers":[5]}]})";
    action(dry, -9); action(wash, -9);
    dosing_available = true;
    action(dry, -9); action(wash, -9);
    dosing_state.paired = true;
    action(dry, -10); action(wash, -10);
    dosing_state.online = true; action(dry, -10);
    dosing_state.report_valid = true; dosing_state.online = false;
    action(dry, -10); action(wash, -10); /* Stale reports cannot authorize. */
    dosing_state.online = true;
    washing.history.locked = true; action(wash, -6);
    washing.history.locked = false;
    washing.history.state = MACHINE_ERROR; action(wash, -3);
    washing.history.state = MACHINE_FREE;
    physical_free = false;
    action(dry, -3); action(wash, -3);
    physical_free = true;
    storage_fails = true; action(dry, -7); action(wash, -7);
    storage_fails = false;
    action(dry, 0); assert(dryer.history.request.coins == 3);
    action(wash, 0); assert(washing.history.stage[0].st_pumps.r[0] == 2);
    action(dry, -4);
    reset_machines(); washing.history.state = MACHINE_BUSY; action(wash, -3);
    action("{", -1); action(R"({"machine":"invalid"})", -2);

    reset_machines(); dosing_available = false; dosing_state = {};
    JsonDocument missing = status();
    JsonVariant d = missing["peripherals"]["dosing"];
    assert(d["mac"] == "FF:FF:FF:FF:FF:FF" && !d["paired"].as<bool>() && d["report"].isNull());
    dosing_available = true; dosing_state.paired = true;
    uint8_t mac[6] = {2,3,4,5,6,7}; memcpy(dosing_state.mac, mac, 6);
    JsonDocument waiting = status();
    assert(waiting["peripherals"]["dosing"]["paired"].as<bool>());
    assert(!waiting["peripherals"]["dosing"]["online"].as<bool>());
    assert(waiting["peripherals"]["dosing"]["report"].isNull());

    dosing_state.online = true; dosing_state.report_valid = true;
    dosing_state.last_report_ms = INT64_C(5000000000);
    auto& r = dosing_state.report;
    memcpy(r.s_mac, mac, 6);
    r.io.input.i = 1.25f;
    r.io.input.opx[0] = 1; r.io.input.opx[2] = 1; r.io.input.alert_n = 1;
    r.io.output.pumps[1] = 1; r.io.output.pumps[3] = 1;
    r.io.output.pumps_cut = 1; r.io.output.fail_rst = 1; r.io.output.valve = 1;
    r.status = DOSING_STATUS_OPERATING; r.mode = DOSING_MODE_MANUAL;
    JsonDocument online = status();
    d = online["peripherals"]["dosing"];
    assert(d["mac"] == "02:03:04:05:06:07" && d["online"].as<bool>() && d["report-valid"].as<bool>());
    assert(d["last-report-ms"].as<int64_t>() == INT64_C(5000000000));
    assert(d["report"]["s_mac"] == "02:03:04:05:06:07");
    assert(d["report"]["io"]["input"]["i"].as<float>() == 1.25f);
    for(int i = 0; i < 4; i++){
        assert(d["report"]["io"]["input"]["opx"][i].as<int>() == r.io.input.opx[i]);
        assert(d["report"]["io"]["output"]["pumps"][i].as<int>() == r.io.output.pumps[i]);
    }
    assert(d["report"]["io"]["input"]["alert_n"].as<int>() == 1);
    assert(d["report"]["io"]["output"]["pumps_cut"].as<int>() == 1);
    assert(d["report"]["io"]["output"]["fail_rst"].as<int>() == 1);
    assert(d["report"]["io"]["output"]["valve"].as<int>() == 1);
    assert(d["report"]["status"].as<int>() == 1 && d["report"]["mode"].as<int>() == 1);
    dosing_state.online = false;
    JsonDocument offline = status();
    assert(!offline["peripherals"]["dosing"]["online"].as<bool>());
    assert(offline["peripherals"]["dosing"]["report"]["io"]["input"]["i"].as<float>() == 1.25f);
    r.io.input.i = NAN;
    JsonDocument invalid_current = status();
    assert(invalid_current["peripherals"]["dosing"]["report"]["io"]["input"]["i"].isNull());
    char tiny[8]; assert(!get_dosing_report(tiny, sizeof(tiny)));
    puts("PASS: washing/dryer -9/-10 guards, no rejected-request mutations, existing validation, full dosing JSON, absent/waiting/online/stale states, 64-bit timestamp and nonfinite current");
}
'''

macro = callback[callback.index("#define create_json("):callback.index("typedef enum {")]
parts = [PREFIX, macro]
for name in ["publish_tx_buf_to_action_topic_", "machine_is_valid_", "action_req_topic_"]:
    marker = f"__callback_priv_lib__ {'cb_machine_select_t_' if name == 'machine_is_valid_' else 'void'} {name}("
    # Skip the forward declaration and select the definition.
    start = callback.index(marker)
    parts.append(function(callback[callback.index(marker, start + len(marker)):], marker))
for name in ["machine_state_to_str", "get_wifi_ap_info", "get_dosing_report", "monitor_publish_report"]:
    result = {"machine_state_to_str": "const char*", "get_wifi_ap_info": "void"}.get(name, "bool")
    parts.append(function(services, f"mqtt_services_priv_lib__ {result} {name}("))
parts.append(TEST)

with tempfile.TemporaryDirectory(prefix="placals-mqtt-test-") as directory:
    temp = Path(directory)
    (temp / "esp_err.h").write_text("typedef int esp_err_t;\n#define ESP_OK 0\n")
    (temp / "freertos").mkdir()
    (temp / "freertos/FreeRTOS.h").write_text("typedef void *SemaphoreHandle_t;\n")
    (temp / "test.cpp").write_text("\n".join(parts))
    command = ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
               "-Wno-missing-field-initializers"]
    for path in [temp, ROOT / "lib/machine", ROOT / "lib/dosing",
                 ROOT / ".pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src"]:
        command += ["-I", str(path)]
    subprocess.run(command + [str(temp / "test.cpp"), "-o", str(temp / "test")], check=True)
    subprocess.run([str(temp / "test")], check=True)
