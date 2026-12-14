#!/usr/bin/env python3
"""Check real pump/relay interruption and the 12-second button event."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
MOCK=r'''
#ifndef MOCK_H
#define MOCK_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
typedef int esp_err_t;
typedef void *SemaphoreHandle_t;
typedef void *TaskHandle_t;
typedef void *EventGroupHandle_t;
typedef unsigned EventBits_t;
typedef void (*TaskFunction_t)(void *);
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY 0xffffffffU
#define pdMS_TO_TICKS(ms) (ms)
#define MAX_SSID_LEN 32
#define MAX_PASSPHRASE_LEN 64
typedef enum {STAGE_1,STAGE_2,STAGE_3,STAGE_4,DONGLE_WAS,DONGLE_DRY,NET_BUTTON,WASHING_STATE,DRYER_STATE} digital_inputs_num_t;
enum {RELAY_WAS,RELAY_DRY};
bool IN_is_activated(int,bool);
bool IN_read_state(int,bool,bool *);
void OUT_activate(int);
void OUT_deactivate(int);
void vTaskDelay(unsigned);
void vTaskSuspend(TaskHandle_t);
int xTaskCreate(TaskFunction_t,const char *,unsigned,void *,int,TaskHandle_t *);
EventGroupHandle_t xEventGroupCreate(void);
EventBits_t xEventGroupSetBits(EventGroupHandle_t,EventBits_t);
EventBits_t xEventGroupWaitBits(EventGroupHandle_t,EventBits_t,int,int,unsigned);
int64_t get_tm_ms(void);
void mqtt_monitor_request_status_update(void);
int mqtt_publish(char *,int);
#define MQTT_ACTION_RES_TOPIC 0
#endif
'''
TEST=r'''
#include <assert.h>
#include <setjmp.h>
#include <string.h>
#include "mock.h"
#include "machine_run.c"
#include "button.c"
factory_file_t factory_file = {0};
machine_t washing = {0}, dryer = {0};
mcp23017_t mcp = {0};
static bool outputs[7], relays[2], stop_on_delay, button_mode, button_pressed;
static bool current_active, current_valid = true;
static unsigned pump_on, used, high_ms, wait_bits, opened;
static int64_t now;
static jmp_buf done;
void vTaskDelay(unsigned ms){
    now += ms;
    if(button_mode){
        if(opened) longjmp(done,1);
        return;
    }
    if(ms==20){
        high_ms += ms;
        if(stop_on_delay) atomic_store(&stop_requested,true);
    }
}
void vTaskSuspend(TaskHandle_t task){}
int xTaskCreate(TaskFunction_t fn,const char *name,unsigned stack,void *arg,int priority,TaskHandle_t *handle){ if(handle) *handle=(void*)1; return pdPASS; }
EventGroupHandle_t xEventGroupCreate(void){ return (void*)1; }
EventBits_t xEventGroupSetBits(EventGroupHandle_t group,EventBits_t bits){ return bits; }
EventBits_t xEventGroupWaitBits(EventGroupHandle_t group,EventBits_t bits,int clear,int all,unsigned timeout){ assert(atomic_load(&stop_requested)); wait_bits=bits; return bits; }
int64_t get_tm_ms(void){ return now; }
bool IN_is_activated(int pin,bool software){ return pin==NET_BUTTON ? button_pressed : (pin==DONGLE_WAS || pin==DONGLE_DRY ? true : current_active); }
bool IN_read_state(int pin,bool software,bool *active){ *active=IN_is_activated(pin,software); return current_valid; }
bool machine_is_free(machine_t *machine){ return true; }
bool machine_verify_boot(machine_t *machine){ return true; }
bool machine_is_locked(machine_t *machine){ return machine->history.locked; }
machine_err_t machine_set_locked(machine_t *machine,machine_bool_t locked){ machine->history.locked=locked; return MACHINE_OK; }
bool dosing_get_state(dosing_state_t *state){ memset(state,0,sizeof(*state)); state->paired=state->online=state->report_valid=true; return true; }
void OUT_activate(int pin){ relays[pin]=true; }
void OUT_deactivate(int pin){ relays[pin]=false; }
bool mcp_write(mcp23017_t *device,mcp_gpio_num_t pin,bool value){ outputs[pin]=value; if(!value) pump_on++; return true; }
machine_err_t machine_set_pump_used(machine_t *machine,machine_stage_num_t stage,uint8_t pump){ used++; return MACHINE_OK; }
machine_err_t machine_set_state(machine_t *machine,machine_st_t state){ machine->history.state=state; return MACHINE_OK; }
void config_portal_open(void){ assert(now>=12000); opened++; button_pressed=false; }
void mqtt_monitor_request_status_update(void){}
int mqtt_publish(char *data,int topic){ return 1; }

int main(void){
    washing.select=MACHINE_WASHING; dryer.select=MACHINE_DRYER;
    washing.history.state=MACHINE_BUSY; current_active=true;
    for(int i=0;i<7;i++) outputs[i]=true;
    machine_pumps_t *pumps=&washing.history.stage[0].st_pumps;
    pumps->c=1; pumps->p[0]=MACHINE_PUMP_3; pumps->r[0]=1;
    factory_file.conf.machines.washing.pumps.activation_time[0]=100;
    factory_file.conf.machines.washing.pumps.activation_time[2]=80;
    activate_stage_pumps(MACHINE_STAGE_1);
    assert(pump_on==1 && used==1 && high_ms==80 && outputs[2]);
    pump_on=used=high_ms=0; stop_on_delay=true;
    activate_stage_pumps(MACHINE_STAGE_1);
    assert(atomic_load(&stop_requested) && pump_on==1 && used==0 && high_ms==20 && outputs[2]);
    activate_stage_pumps(MACHINE_STAGE_1); assert(pump_on==1);

    atomic_store(&stop_requested,false);
    dryer.history.request.coins=4;
    factory_file.conf.machines.dryer.insert_coin_conf.pulse_ms.high=5000;
    high_ms=0; insert_coins(&dryer);
    assert(atomic_load(&stop_requested) && !relays[RELAY_DRY] && high_ms==20);

    for(int i=0;i<7;i++) outputs[i]=false;
    relays[0]=relays[1]=true;
    was_task_hand=(void*)1; dry_task_hand=(void*)2; stop_events=(void*)1;
    washing.history.state=dryer.history.state=MACHINE_BUSY;
    washing.history.request.req=dryer.history.request.req=true;
    machines_finish();
    assert(wait_bits==3 && !relays[0] && !relays[1]);
    for(int i=0;i<7;i++) assert(outputs[i]);
    assert(washing.history.state==MACHINE_FREE && dryer.history.state==MACHINE_FREE);
    assert(!washing.history.request.req && !dryer.history.request.req);

    atomic_store(&stop_requested,false); stop_on_delay=false;
    current_active=true; current_valid=true;
    assert(wait_machine_busy_signal(&dryer));
    current_valid=false; now=0;
    assert(!wait_machine_busy_signal(&dryer) && now>=15000);
    current_valid=true; current_active=false; now=0;
    assert(!wait_machine_busy_signal(&dryer) && now>=15000);

    button_mode=true; button_pressed=true; now=0;
    if(!setjmp(done)) netbtn_task(NULL);
    assert(opened==1 && now<=12300);
    puts("PASS: timer indexed by pump, long pump/coin pulse interrupted in 20 ms, outputs off after both workers acknowledge, requests cleared, and portal event after 12-second hold");
}
'''
with tempfile.TemporaryDirectory(prefix="placals-stop-test-") as directory:
    temp=Path(directory)
    (temp/"mock.h").write_text(MOCK)
    for name in ["esp_err.h","esp_wifi.h","IOs.h","get_time.h","mqtt.h","mqtt_services.h",
                 "freertos/FreeRTOS.h","freertos/event_groups.h"]:
        target=temp/name
        target.parent.mkdir(parents=True,exist_ok=True)
        target.write_text('#include "mock.h"\n')
    (temp/"test.c").write_text(TEST)
    command=["cc","-std=c11","-Wall","-Wextra","-Werror","-Wno-unused-parameter","-Wno-unused-function","-ffunction-sections","-Wl,--gc-sections"]
    for path in [temp,ROOT/"lib/machine",ROOT/"lib/mcp2307",ROOT/"lib/button",ROOT/"lib/config_portal",ROOT/"lib/dosing",ROOT/"lib/factory_data",ROOT/"lib/fw_run",ROOT/"lib/utils"]:
        command += ["-I",str(path)]
    subprocess.run(command+[str(temp/"test.c"),"-o",str(temp/"test")],check=True)
    subprocess.run([str(temp/"test")],check=True)
