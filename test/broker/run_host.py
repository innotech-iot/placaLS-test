#!/usr/bin/env python3
"""Test real Mbed TLS validation, MQTT setup and factory provisioning natively."""
from pathlib import Path
import base64
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MBED = Path(os.environ.get("MBEDTLS_SOURCE", str(Path.home() / ".platformio/packages/framework-espidf/components/mbedtls/mbedtls")))
BUILD = Path("/tmp/placals-mbedtls-host")


def run(command, **kwargs):
    result = subprocess.run(command, capture_output=True, text=True, **kwargs)
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    return result


def function(source, marker):
    start = source.index(marker)
    return source[start:source.index("\n}\n", start) + 3]


MOCK = r'''
#ifndef BROKER_MOCK_H
#define BROKER_MOCK_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NOT_FOUND -2
#define ESP_ERR_INVALID_ARG -3
#define ESP_ERR_INVALID_SIZE -4
#define ESP_ERR_INVALID_RESPONSE -5
#define ESP_ERR_NO_MEM -6
#define ESP_EVENT_ANY_ID -1
typedef int esp_err_t;
typedef const char *esp_event_base_t;
typedef void *esp_mqtt_client_handle_t;
typedef enum {MQTT_EVENT_CONNECTED, MQTT_EVENT_DISCONNECTED, MQTT_EVENT_DATA, MQTT_EVENT_ERROR} esp_mqtt_event_id_t;
typedef struct {
    const char *topic; int topic_len;
    const char *data; int data_len;
    int total_data_len, current_data_offset;
} esp_mqtt_event_t;
typedef struct {
    struct {
        struct {const char *uri;} address;
        struct {const char *certificate; size_t certificate_len;} verification;
    } broker;
    struct {
        const char *client_id;
        struct {const char *certificate; size_t certificate_len; const char *key; size_t key_len;} authentication;
    } credentials;
    struct {int size;} buffer;
    struct {int priority, stack_size;} task;
    struct {int keepalive; struct {const char *msg; int msg_len, qos;} last_will;} session;
} esp_mqtt_client_config_t;
typedef void (*event_handler_t)(void *,esp_event_base_t,int32_t,void *);
#ifdef __cplusplus
extern "C" {
#endif
const char *esp_err_to_name(esp_err_t);
void esp_fill_random(void *,size_t);
void mock_delay(int);
esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t *);
esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t,int,event_handler_t,void *);
esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t);
esp_err_t esp_mqtt_client_stop(esp_mqtt_client_handle_t);
esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t);
int esp_mqtt_client_publish(esp_mqtt_client_handle_t,const char *,const char *,int,int,int);
int esp_mqtt_client_subscribe_single(esp_mqtt_client_handle_t,const char *,int);
void mqtt_callback(const char *,char *);
#ifdef __cplusplus
}
#endif
#endif
'''
PREFIX = r'''
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <sys/random.h>
#include "mock.h"
#include "mqtt.h"
#include "aes128.h"
#include "ArduinoJson.h"
#include "mbedtls/platform_util.h"
extern "C" {
#include "check_broker_file.h"
bool is_valid_certificate_key_pair(const char *,const char *) __attribute__((weak));
extern esp_mqtt_client_handle_t mqtt;
}
#define __callback_priv_lib__ static inline
static std::map<std::string,std::string> files;
static int init_calls, writes, callbacks;
static bool fail_save, fail_rename;
static event_handler_t handler;
static esp_mqtt_client_config_t last_config;
bool ca_recv, cert_recv, key_recv;
extern "C" const char *esp_err_to_name(esp_err_t err){ return "test error"; }
extern "C" void esp_fill_random(void *data,size_t len){ assert(getrandom(data,len,0)==(ssize_t)len); }
extern "C" void mock_delay(int ms){}
extern "C" esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t *conf){ init_calls++; last_config=*conf; return (void *)1; }
extern "C" esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t client,int id,event_handler_t callback,void *arg){ handler=callback; return ESP_OK; }
extern "C" esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t client){ return ESP_OK; }
extern "C" esp_err_t esp_mqtt_client_stop(esp_mqtt_client_handle_t client){ return ESP_OK; }
extern "C" esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t client){ return ESP_OK; }
extern "C" int esp_mqtt_client_publish(esp_mqtt_client_handle_t client,const char *topic,const char *data,int len,int qos,int retain){ return 1; }
extern "C" int esp_mqtt_client_subscribe_single(esp_mqtt_client_handle_t client,const char *topic,int qos){ return 1; }
extern "C" esp_err_t aes128_load_file(const char *path,char *data,size_t size){
    if(!path || !files.count(path)) return ESP_ERR_NOT_FOUND;
    const auto& value=files.at(path);
    if(value.size()>=size) return ESP_ERR_INVALID_SIZE;
    memcpy(data,value.c_str(),value.size()+1); return ESP_OK;
}
extern "C" esp_err_t aes128_save_file(const char *path,const char *data,size_t size){
    writes++;
    if(fail_save) return ESP_FAIL;
    files[path]=std::string(data,size); return ESP_OK;
}
static int broker_mkdir(const char *path,int mode){ return 0; }
static int broker_rename(const char *from,const char *to){
    if(fail_rename || !files.count(from)) return -1;
    files[to]=files.at(from); files.erase(from); return 0;
}
static int broker_remove(const char *path){ files.erase(path); return 0; }
static std::string read(const char *name){ std::ifstream in(name); assert(in); return std::string(std::istreambuf_iterator<char>(in),{}); }
'''
TEST = r'''
extern "C" void mqtt_callback(const char *topic,char *data){ callbacks++; }
static void deliver(const std::string& document,int doc){
#if FIRMWARE_RUN == 0
    JsonDocument json; json["result"]=1; json["document"]=document;
    std::string payload; serializeJson(json,payload); broker_recv_doc(payload.c_str(),doc);
#endif
}
int main(int argc,char **argv){
    assert(argc==2);
    auto rsa=read("rsa.key"), rsa_pkcs1=read("rsa-pkcs1.key"), rsa_cert=read("rsa.crt");
    auto ec=read("ec.key"), ec_sec1=read("ec-sec1.key"), ec_cert=read("ec.crt"), other=read("other.key");
    mqtt_conn_t conn={"mqtts://test:8883","laundryctrl-001122334455","ca","cert","key"};
    if(!strcmp(argv[1],"validation")){
        assert(!is_valid_certificate(NULL) && !is_valid_private_key(NULL));
        assert(!is_valid_certificate("") && !is_valid_private_key(""));
        assert(!is_valid_private_key("-----BEGIN RSA PRIVATE KEY-----\nAAAA\n-----END RSA PRIVATE KEY-----\n"));
        assert(is_valid_private_key(rsa.c_str()) && is_valid_private_key(rsa_pkcs1.c_str()));
        assert(is_valid_private_key(ec.c_str()) && is_valid_private_key(ec_sec1.c_str()));
        assert(!is_valid_private_key(read("ec-inconsistent.key").c_str()));
        assert(is_valid_certificate(rsa_cert.c_str()) && is_valid_certificate(ec_cert.c_str()));
        assert(is_valid_certificate((rsa_cert+ec_cert).c_str()));
        assert(!is_valid_certificate((rsa_cert+"-----BEGIN CERTIFICATE-----\nAAAA\n-----END CERTIFICATE-----\n").c_str()));
        assert(!is_valid_certificate((rsa_cert+"garbage").c_str()));
        assert(!is_valid_private_key((rsa+"garbage").c_str()));
        assert(!is_valid_private_key((ec+ec).c_str()));
        assert(is_valid_certificate_key_pair);
        assert(is_valid_certificate_key_pair(ec_cert.c_str(),ec.c_str()));
        assert(is_valid_certificate_key_pair(rsa_cert.c_str(),rsa_pkcs1.c_str()));
        assert(!is_valid_certificate_key_pair(ec_cert.c_str(),other.c_str()));
        auto bootstrap_ca=read(REPO_BROKER "/ca.pem"), bootstrap_cert=read(REPO_BROKER "/esp-teste-01.pem");
        auto bootstrap_key=read(REPO_BROKER "/esp-teste-01.key");
        assert(is_valid_certificate(bootstrap_ca.c_str()) && is_valid_private_key(bootstrap_key.c_str()));
        assert(is_valid_certificate_key_pair(bootstrap_cert.c_str(),bootstrap_key.c_str()));
    } else if(!strcmp(argv[1],"connection")){
        files={{"ca",rsa_cert},{"cert",ec_cert},{"key",ec}};
        assert(mqtt_connection(&conn)==ESP_OK && init_calls==1);
        assert(is_valid_certificate(last_config.broker.verification.certificate));
        assert(is_valid_certificate_key_pair);
        assert(is_valid_certificate_key_pair(last_config.credentials.authentication.certificate,last_config.credentials.authentication.key));
        assert(last_config.broker.verification.certificate_len==strlen(last_config.broker.verification.certificate)+1);
#if FIRMWARE_RUN == 1
        mqtt=NULL; init_calls=0; files["cert"]="broken";
        assert(mqtt_connection(&conn)!=ESP_OK && !init_calls);
        files["cert"]=ec_cert; files["key"]=other;
        assert(mqtt_connection(&conn)!=ESP_OK && !init_calls);
        files["key"]=ec; files["ca"]="broken";
        assert(mqtt_connection(&conn)!=ESP_OK && !init_calls);
        conn.ca_path=NULL; conn.cert_path=NULL; conn.pkey_path=NULL; conn.uri="mqtt://test:1883";
        assert(mqtt_connection(&conn)==ESP_OK && init_calls==1);
#endif
    } else if(!strcmp(argv[1],"provision")){
#if FIRMWARE_RUN == 0
        deliver(rsa_cert,-1); deliver(rsa_cert,3); assert(!writes);
        broker_recv_doc("{",0);
        broker_recv_doc("{\"result\":1,\"document\":42}",0);
        broker_recv_doc("{\"result\":0,\"document\":\"test\"}",0);
        assert(!writes);
        deliver("broken",0); deliver("broken",1); deliver("broken",2); assert(!writes);
        deliver(rsa_cert,0); deliver(ec_cert,1); assert(ca_recv && cert_recv && !key_recv);
        int before=writes; deliver(other,2); assert(!key_recv && writes==before);
        deliver(ec,2); assert(key_recv);
        auto previous=files;
        deliver(rsa_cert,1); assert(files==previous);
        deliver(ec_cert+std::string(1,'\0')+"garbage",1); assert(files==previous);
        deliver(std::string(5000,'A'),2); assert(files==previous);
        cert_recv=false; fail_save=true; deliver(ec_cert,1); assert(!cert_recv && files==previous);
        fail_save=false; fail_rename=true; deliver(ec_cert,1); assert(!cert_recv && files==previous);
        fail_rename=false; deliver(ec_cert,1); assert(cert_recv);
        files.clear(); ca_recv=cert_recv=key_recv=false;
        deliver(ec,2); assert(key_recv && !cert_recv);
        before=writes; deliver(rsa_cert,1); assert(!cert_recv && writes==before);
        deliver(ec_cert,1); assert(cert_recv && key_recv);
#endif
    } else if(!strcmp(argv[1],"fragments")){
        files={{"ca",rsa_cert},{"cert",ec_cert},{"key",ec}};
        assert(mqtt_connection(&conn)==ESP_OK);
        std::string topic="laundryctrl-001122334455/broker/res/ca", payload="{\"result\":1,\"document\":\"test\"}";
        esp_mqtt_event_t event={topic.c_str(),(int)topic.size(),payload.c_str(),10,(int)payload.size(),0};
        handler(NULL,NULL,MQTT_EVENT_DATA,&event); assert(!callbacks);
        event.topic=NULL; event.topic_len=0; event.data=payload.c_str()+10;
        event.data_len=(int)payload.size()-10; event.current_data_offset=10;
        handler(NULL,NULL,MQTT_EVENT_DATA,&event); assert(callbacks==1);
        event.topic=topic.c_str(); event.topic_len=(int)topic.size(); event.data=payload.c_str();
        event.data_len=10; event.current_data_offset=0;
        handler(NULL,NULL,MQTT_EVENT_DATA,&event);
        event.current_data_offset=11;
        handler(NULL,NULL,MQTT_EVENT_DATA,&event); assert(callbacks==1);
        event.current_data_offset=0; event.total_data_len=5000;
        handler(NULL,NULL,MQTT_EVENT_DATA,&event); assert(callbacks==1);
        std::string large_topic(160,'T');
        event.topic=large_topic.c_str(); event.topic_len=(int)large_topic.size();
        event.total_data_len=event.data_len;
        handler(NULL,NULL,MQTT_EVENT_DATA,&event); assert(callbacks==1);
    } else { assert(false); }
    printf("PASS: %s (firmware=%d)\n",argv[1],FIRMWARE_RUN);
}
'''

run(["cmake", "-S", str(MBED), "-B", str(BUILD), "-DENABLE_TESTING=OFF", "-DENABLE_PROGRAMS=OFF",
     "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5"])
run(["cmake", "--build", str(BUILD), "--target", "mbedx509", "-j", "8"])
with tempfile.TemporaryDirectory(prefix="placals-broker-") as directory:
    temp=Path(directory)
    for name, algorithm in [("rsa", ["rsa:2048"]), ("ec", ["ec", "-pkeyopt", "ec_paramgen_curve:P-256"])]:
        run(["openssl", "req", "-x509", "-newkey", *algorithm, "-nodes", "-days", "1", "-subj", "/CN=broker-test",
             "-keyout", str(temp / (name+".key")), "-out", str(temp / (name+".crt"))])
    run(["openssl", "rsa", "-in", str(temp / "rsa.key"), "-traditional", "-out", str(temp / "rsa-pkcs1.key")])
    run(["openssl", "ec", "-in", str(temp / "ec.key"), "-out", str(temp / "ec-sec1.key")])
    sec1=(temp / "ec-sec1.key").read_text().splitlines()
    der=bytearray(base64.b64decode("".join(sec1[1:-1])))
    scalar=der.index(b"\x04\x20")+2
    der[scalar+31]^=1
    encoded=base64.b64encode(der).decode()
    (temp / "ec-inconsistent.key").write_text(sec1[0]+"\n"+"\n".join(encoded[i:i+64] for i in range(0,len(encoded),64))+"\n"+sec1[-1]+"\n")
    run(["openssl", "genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", str(temp / "other.key")])
    (temp / "mock.h").write_text(MOCK)
    for name in ["esp_err.h", "esp_random.h", "mqtt_client.h"]:
        (temp / name).write_text('#include "mock.h"\n')
    (temp / "fw_run.h").write_text("#define FAC_FW 0\n#define PROD_FW 1\n")
    (temp / "callback.h").write_text('#include "mock.h"\n')
    (temp / "macros").mkdir()
    (temp / "macros/macros.h").write_text('#include <string.h>\n#define __empty_mem__ {0}\n#define __atrstr__(d,op,s) strcpy(d,s)\n#define __delay__(ms) mock_delay(ms)\n')
    assembly='.section .rodata\n'
    for symbol, file in [("broker_ca_pem", "rsa.crt"), ("broker_esp_teste_01_pem", "ec.crt"), ("broker_esp_teste_01_key", "ec.key")]:
        assembly+=f'.global _binary_{symbol}_start\n.global _binary_{symbol}_end\n_binary_{symbol}_start:\n.incbin "{temp / file}"\n_binary_{symbol}_end:\n'
    assembly+='.section .note.GNU-stack,"",@progbits\n'
    (temp / "bootstrap.S").write_text(assembly)
    callback=(ROOT / "lib/MQTT/callback.cpp").read_text()
    definition=function(callback, '__callback_priv_lib__ void broker_recv_doc(const char *data, int doc){')
    (temp / "test.cpp").write_text(PREFIX+'\n#if FIRMWARE_RUN == 0\n#define mkdir broker_mkdir\n#define rename broker_rename\n#define remove broker_remove\n'+definition+'\n#undef mkdir\n#undef rename\n#undef remove\n#endif\n'+TEST)
    includes=["-I",str(temp),"-I",str(ROOT / "lib/MQTT"),"-I",str(ROOT / "lib/aes128"),
              "-I",str(MBED / "include"),"-I",str(ROOT / ".pio/libdeps/esp32-s3-devkitc-1/ArduinoJson/src")]
    checks=["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
    run(["cc", "-std=c11", *checks, *includes, "-c", str(ROOT / "lib/MQTT/check_broker_file.c"), "-o", str(temp / "check.o")])
    failures=[]
    for firmware, cases in [(1,["validation","connection","fragments"]),(0,["connection","provision"])]:
        run(["cc", "-std=gnu11", *checks, f"-DFIRMWARE_RUN={firmware}", *includes, "-c", str(ROOT / "lib/MQTT/mqtt.c"), "-o", str(temp / "mqtt.o")])
        run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
             *checks, f'-DREPO_BROKER="{ROOT / "broker"}"', f"-DFIRMWARE_RUN={firmware}", *includes, str(temp / "test.cpp"), str(temp / "check.o"), str(temp / "mqtt.o"),
             str(temp / "bootstrap.S"), str(BUILD / "library/libmbedx509.a"), str(BUILD / "library/libmbedcrypto.a"),
             str(BUILD / "3rdparty/everest/libeverest.a"), str(BUILD / "3rdparty/p256-m/libp256m.a"), "-o", str(temp / "test")])
        for case in cases:
            result=subprocess.run([str(temp / "test"),case],cwd=temp,capture_output=True,text=True)
            if result.returncode:
                print(result.stdout+result.stderr)
                failures.append(f"{case} (firmware={firmware})")
            else:
                print(result.stdout.strip().splitlines()[-1])
    if failures:
        raise SystemExit("FAIL: "+", ".join(failures))
