#!/usr/bin/env python3
"""Exercise the real portal/settings code with ArduinoJson and mock Wi-Fi/HTTP."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MOCK = r'''
#ifndef MOCK_H
#define MOCK_H
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using String = std::string;
typedef int esp_err_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 1
#define ESP_ERR_NO_MEM 2
#define MAX_SSID_LEN 32
#define MAX_PASSPHRASE_LEN 64
#define WIFI_AP 2
#define HTTP_GET 0
#define HTTP_POST 1
#define LED_CONFIG_STATE 5
#define pdPASS 1
#define pdTRUE 1
#define portMAX_DELAY 0xffffffffU
#define pdMS_TO_TICKS(ms) (ms)
static std::vector<std::string> events;
static uint32_t clock_ms;
static int notifications, restarts;
struct IPAddress { int a,b,c,d; IPAddress(int aa,int bb,int cc,int dd):a(aa),b(bb),c(cc),d(dd){} };
struct WiFiMock {
    int current_mode = 0;
    std::string ssid;
    void setAutoReconnect(bool value){ if(value) std::abort(); }
    bool disconnect(bool off){ events.push_back("disconnect"); return true; }
    bool mode(int mode){ current_mode=mode; events.push_back("ap-mode"); return true; }
    bool softAPConfig(IPAddress ip, IPAddress gateway, IPAddress subnet){ return ip.a == 192 && ip.d == 1; }
    bool softAP(const char *id){ ssid=id; events.push_back("ap-start"); return true; }
};
static WiFiMock WiFi;
struct MDNSMock {
    std::string host;
    void end(){}
    bool begin(const char *id){ host=id; return true; }
    void addService(const char *,const char *,int){}
};
static MDNSMock MDNS;
struct ESPMock { void restart(){ restarts++; } };
static ESPMock ESP;
struct WebServer {
    int code=0;
    std::string response, plain, token;
    WebServer(IPAddress,int){}
    void sendHeader(const char *,const char *){}
    void send(int status,const char *,const std::string& body){ code=status; response=body; }
    std::string header(const char *){ return token; }
    bool hasArg(const char *){ return !plain.empty(); }
    std::string arg(const char *){ return plain; }
    void collectHeaders(const char **,int){}
    template<class F> void on(const char *,int,F){}
    template<class F> void onNotFound(F){}
    void send_P(int,const char *,const char *,size_t){}
    void begin(){ events.push_back("server-start"); }
    void handleClient(){}
};
static const char *wifi_generate_device_id(){ return "laundryctrl-14C19F4429B4"; }
static void wifi_config_stop_reconnect(){ events.push_back("reconnect-blocked"); }
static bool wifi_config_lock(){ events.push_back("wifi-lock"); return true; }
static void mqtt_stop(){ events.push_back("mqtt-stop"); }
static void machines_finish(){ events.push_back("machines-stop"); }
static void dosing_pause(){ events.push_back("dosing-pause"); }
static void set_led_state(int){}
static uint32_t millis(){ return clock_ms; }
static void esp_fill_random(void *buf,size_t size){ memset(buf,0x77,size); }
static int xTaskCreate(TaskFunction_t,const char *,unsigned,void *,int,TaskHandle_t *handle){ *handle=(void*)1; return pdPASS; }
static void xTaskNotifyGive(TaskHandle_t task){ notifications++; }
static unsigned ulTaskNotifyTake(int,unsigned){ return 1; }
static void vTaskDelay(unsigned){}
#endif
'''
TEST = r'''
#include <cassert>
#include <cstdlib>
#include <cerrno>
#include <sys/stat.h>
#include "mock.h"
#include "config_settings.cpp"

static bool fail_rename = false;
static const char *local_path(const char *path){
    if(!strcmp(path,"/lfs/sys")) return "sys";
    if(!strcmp(path,"/lfs/sys/factory.bin")) return "sys/factory.bin";
    if(!strcmp(path,"/lfs/sys/factory.tmp")) return "sys/factory.tmp";
    std::abort();
}
static FILE *local_fopen(const char *path,const char *mode){ return fopen(local_path(path),mode); }
static int local_mkdir(const char *path,unsigned mode){ return mkdir(local_path(path),mode); }
static int local_remove(const char *path){ return remove(local_path(path)); }
static int local_rename(const char *src,const char *dst){ if(fail_rename){ errno=EIO; return -1; } return rename(local_path(src),local_path(dst)); }
#define fopen local_fopen
#define mkdir local_mkdir
#define remove local_remove
#define rename local_rename
#include "factory_conf.c"
#undef fopen
#undef mkdir
#undef remove
#undef rename

extern const uint8_t config_html_start[] asm("_binary_html_config_html_start") = {0};
extern const uint8_t config_html_end[] asm("_binary_html_config_html_end") = {0};
#include "config_portal.cpp"

static factory_file_t stored(){
    factory_file_t file;
    FILE *handle=fopen("sys/factory.bin","rb"); assert(handle);
    assert(fread(&file,sizeof(file),1,handle)==1); fclose(handle); return file;
}
static void serialize(JsonDocument& doc){ server.plain.clear(); serializeJson(doc,server.plain); }
int main(){
    factory_file.stage=FACTORY_STAGE_4;
    auto& conf=factory_file.conf;
    strcpy(conf.broker.hostname,"broker-preserved"); conf.broker.port=8883; conf.broker.has_tls=1;
    strcpy(conf.wifi.network_1.ssid,"Current network"); strcpy(conf.wifi.network_1.pswd,"current-password"); conf.wifi.net_useds=1;
    conf.machines.washing.current_conf={123,45}; conf.machines.dryer.current_conf={678,90};
    conf.machines.washing.insert_coin_conf.pulse_ms={500,600};
    for(int i=0;i<7;i++) conf.machines.washing.pumps.activation_time[i]=1000+i;
    assert(factory_file_save());

    config_portal_open(); assert(!notifications);
    assert(config_portal_init()==ESP_OK && config_portal_init()==ESP_ERR_INVALID_STATE);
    config_portal_open(); assert(notifications==1);
    assert(start_portal_() && config_portal_is_active());
    assert(events[0]=="reconnect-blocked" && events[1]=="mqtt-stop" && events[2]=="machines-stop");
    assert(WiFi.current_mode==WIFI_AP && WiFi.ssid=="laundryctrl-14C19F4429B4" && MDNS.host==WiFi.ssid);
    assert(events.back()=="server-start");

    handle_get_config_(); assert(server.code==200);
    JsonDocument doc; assert(!deserializeJson(doc,server.response));
    assert(doc["wifi"].size()==4 && doc["timers"].size()==7);
    assert(doc["wifi"][0]["ssid"]=="Current network" && doc["wifi"][0]["pswd"]=="current-password");
    assert(doc["current"]["washing"]["operating"].as<int>()==123 && doc["timers"][6].as<int>()==1006);
    assert(doc["broker"].isNull());
    server.token=doc["token"].as<const char*>();

    factory_conf_t changed;
    JsonDocument invalid; invalid.set(doc);
    invalid["wifi"][0]["enabled"]=false;
    assert(config_settings_parse(invalid.as<JsonVariantConst>(),&conf,&changed));
    invalid.set(doc); invalid["timers"][0]=-1;
    assert(config_settings_parse(invalid.as<JsonVariantConst>(),&conf,&changed));
    invalid.set(doc); invalid["current"]["dryer"]["idle"]=1.5;
    assert(config_settings_parse(invalid.as<JsonVariantConst>(),&conf,&changed));
    invalid.set(doc); invalid["current"]["dryer"]["idle"]=678;
    assert(config_settings_parse(invalid.as<JsonVariantConst>(),&conf,&changed));
    invalid.set(doc); invalid["current"]["dryer"]["operating"]=1;
    assert(config_settings_parse(invalid.as<JsonVariantConst>(),&conf,&changed));
    invalid.set(doc); invalid["timers"][0]=UINT64_C(4294967296);
    assert(config_settings_parse(invalid.as<JsonVariantConst>(),&conf,&changed));
    invalid.set(doc); invalid["wifi"][0]["ssid"]=std::string(33,'a');
    assert(config_settings_parse(invalid.as<JsonVariantConst>(),&conf,&changed));

    doc["wifi"][0]["ssid"]="New network";
    doc["timers"][2]=UINT32_MAX;
    doc["current"]["washing"]["operating"]=999;
    doc["broker"]["hostname"]="must-be-ignored";
    serialize(doc);
    std::string token=server.token; server.token="wrong";
    handle_save_(); assert(server.code==403 && !restart_requested);
    server.token=token;
    serialize(invalid); handle_save_(); assert(server.code==400 && !restart_requested);
    factory_file_t before=stored();
    serialize(doc); fail_rename=true; handle_save_();
    assert(server.code==500 && !restart_requested);
    factory_file_t after=stored(); assert(!memcmp(&before,&after,sizeof(before)));
    fail_rename=false; handle_save_(); assert(server.code==200 && restart_requested);
    after=stored();
    assert(after.stage==FACTORY_STAGE_4 && !strcmp(after.conf.broker.hostname,"broker-preserved"));
    assert(after.conf.broker.port==8883 && after.conf.broker.has_tls==1);
    assert(after.conf.machines.washing.insert_coin_conf.pulse_ms.high==500);
    assert(!strcmp(after.conf.wifi.network_1.ssid,"New network"));
    assert(after.conf.machines.washing.pumps.activation_time[2]==UINT32_MAX);
    assert(after.conf.machines.washing.current_conf.operating==999);
    assert(!strcmp(factory_file.conf.wifi.network_1.ssid,"Current network")); /* Apply at reboot. */
    handle_save_(); assert(server.code==409);
    restart_requested=false; handle_restart_(); assert(server.code==200 && restart_requested);
    factory_file_t final=stored(); assert(!memcmp(&after,&final,sizeof(after)));
    puts("PASS: config_portal_open notification, maintenance order, AP-only/mDNS identity, prefilled values, validation, session token, atomic save, preserved broker/stage/pulses and restart without saving");
}
'''
with tempfile.TemporaryDirectory(prefix="placals-config-test-") as directory:
    temp=Path(directory)
    (temp/"mock.h").write_text(MOCK)
    for name in ["Arduino.h","WiFi.h","WebServer.h","ESPmDNS.h","esp_wifi.h","esp_random.h",
                 "esp_err.h","wifi.hpp","mqtt.h","machine.h","dosing.h","led.h"]:
        (temp/name).write_text('#include "mock.h"\n')
    # Normalize the C zero initializer for inclusion in the native C++ harness.
    (temp/"factory_conf.c").write_text((ROOT/"lib/factory_data/factory_conf.c").read_text().replace("factory_file_t factory_file = { 0 };", "factory_file_t factory_file = {};"))
    (temp/"test.cpp").write_text(TEST)
    command=["c++","-std=c++17","-Wall","-Wextra","-Werror","-Wno-unused-parameter"]
    for path in [temp,ROOT/"lib/config_portal",ROOT/"lib/factory_data",ROOT/".pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src"]:
        command += ["-I",str(path)]
    subprocess.run(command+[str(temp/"test.cpp"),"-o",str(temp/"test")],check=True)
    subprocess.run([str(temp/"test")],cwd=temp,check=True)
