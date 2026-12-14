#!/usr/bin/env python3
"""Exercise production history recovery and workers with simulated hardware."""
from pathlib import Path
import ast
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
# Reuse only the hardware declarations; do not execute the portal test runner.
tree = ast.parse((ROOT / "test/config_portal/run_stop.py").read_text())
MOCK = next(ast.literal_eval(n.value) for n in tree.body
            if isinstance(n, ast.Assign) and any(getattr(t, "id", "") == "MOCK" for t in n.targets))
MOCK = MOCK.replace("#endif", """
SemaphoreHandle_t xSemaphoreCreateMutex(void);
int xSemaphoreTake(SemaphoreHandle_t,unsigned);
void xSemaphoreGive(SemaphoreHandle_t);
#endif
""")
TEST = r'''
#include <assert.h>
#include <string.h>
#include <sys/stat.h>
#include "mock.h"
#include "dosing.h"
static bool fail_write, fail_rename, fail_lock;
static bool require_outputs_off;
static void assert_outputs_off(void);
static FILE *local_fopen(const char *path, const char *mode){
    if(require_outputs_off && mode[0]=='w') assert_outputs_off();
    if(fail_write && mode[0]=='w') return NULL;
    return fopen(path[0]=='/' ? path+1 : path, mode);
}
static int local_mkdir(const char *path, unsigned mode){ return mkdir(path+1, mode); }
static int local_rename(const char *old, const char *next){ return fail_rename ? -1 : rename(old+1,next+1); }
static int local_remove(const char *path){ return remove(path+1); }
#define fopen local_fopen
#define mkdir local_mkdir
#define rename local_rename
#define remove local_remove
#include "machine.c"
#include "machine_run.c"
#undef fopen
#undef mkdir
#undef rename
#undef remove
factory_file_t factory_file = {0};
mcp23017_t mcp = {0};
static bool active, valid=true, dongle=true, online=true;
static bool outputs[7], relays[2], error_on_delay, fail_mcp, offline_on_delay, invalid_on_delay, dongle_on_delay;
static unsigned pump_on, coin_on;
static unsigned pump_delay_ms;
static int result;
static int64_t now;
static void assert_outputs_off(void){
    for(int i=0;i<7;i++) assert(outputs[i]);
    assert(!relays[0] && !relays[1]);
}
SemaphoreHandle_t xSemaphoreCreateMutex(void){ return (void *)1; }
int xSemaphoreTake(SemaphoreHandle_t s,unsigned timeout){ return !fail_lock; }
void xSemaphoreGive(SemaphoreHandle_t s){}
void vTaskDelay(unsigned ms){
    now+=ms;
    if(ms==20 && !outputs[2]) pump_delay_ms+=ms;
    if(error_on_delay && ms==20) dryer.history.state=MACHINE_ERROR;
    if(offline_on_delay && ms==20){ online=false; require_outputs_off=true; }
    if(invalid_on_delay && ms==20){ valid=false; require_outputs_off=true; }
    if(dongle_on_delay && ms==20){ dongle=false; require_outputs_off=true; }
}
void vTaskSuspend(TaskHandle_t task){}
int xTaskCreate(TaskFunction_t fn,const char *name,unsigned stack,void *arg,int priority,TaskHandle_t *handle){ if(handle) *handle=(void*)1; return pdPASS; }
EventGroupHandle_t xEventGroupCreate(void){ return (void*)1; }
EventBits_t xEventGroupSetBits(EventGroupHandle_t group,EventBits_t bits){ return bits; }
EventBits_t xEventGroupWaitBits(EventGroupHandle_t group,EventBits_t bits,int clear,int all,unsigned timeout){ return bits; }
int64_t get_tm_ms(void){ return now; }
bool IN_read_state(int pin,bool software,bool *state){
    if(pin<=STAGE_4){ *state=pin==STAGE_1; return true; }
    *state=(pin==DONGLE_WAS || pin==DONGLE_DRY) ? dongle : (!valid || active);
    return pin==DONGLE_WAS || pin==DONGLE_DRY || valid;
}
bool IN_is_activated(int pin,bool software){ bool state; IN_read_state(pin,software,&state); return state; }
IO_t software_in[DINPUTS_PIN_COUNT + AINPUTS_PIN_COUNT];
void OUT_activate(int pin){ relays[pin]=true; coin_on++; active=true; }
void OUT_deactivate(int pin){ relays[pin]=false; }
bool mcp_write(mcp23017_t *device,mcp_gpio_num_t pin,bool value){
    if(fail_mcp) return false;
    outputs[pin]=value; if(!value) pump_on++;
    return true;
}
bool dosing_get_state(dosing_state_t *state){ memset(state,0,sizeof(*state)); state->paired=true; state->report_valid=true; state->online=online; return true; }
void mqtt_monitor_request_status_update(void){}
int mqtt_publish(char *data,int topic){ sscanf(data,"{'result': %d}",&result); return 1; }

int main(int argc,char **argv){
    assert(argc==2);
    mkdir("lfs",0700);
    assert(machine_setup(&washing,MACHINE_WASHING)==MACHINE_OK);
    assert(machine_setup(&dryer,MACHINE_DRYER)==MACHINE_OK);
    for(int i=0;i<7;i++) outputs[i]=true;
    machine_pumps_t *p=&washing.history.stage[0].st_pumps;
    p->c=1; p->p[0]=MACHINE_PUMP_3; p->r[0]=1;
    factory_file.conf.machines.washing.pumps.activation_time[2]=80;
    factory_file.conf.machines.washing.insert_coin_conf.pulse_ms.high=80;
    if(!strcmp(argv[1],"tracking")){
        active=true; washing.history.state=MACHINE_BUSY;
        activate_stage_pumps(MACHINE_STAGE_1);
        assert(pump_on==1 && p->u[0]==1);
        activate_stage_pumps(MACHINE_STAGE_1); assert(pump_on==1);
        machine_set_state(&washing,MACHINE_BUSY);
        machine_setup(&washing,MACHINE_WASHING);
        activate_stage_pumps(MACHINE_STAGE_1); assert(pump_on==1);
    } else if(!strcmp(argv[1],"boot-unknown")){
        active=true; machine_set_state(&washing,MACHINE_BUSY); valid=false;
        machine_setup(&washing,MACHINE_WASHING);
        washing_controller(); assert(pump_on==0);
        valid=true; washing_controller(); assert(pump_on==1);
        washing_controller(); assert(pump_on==1);
    } else if(!strcmp(argv[1],"boot-offline")){
        active=true; machine_set_state(&washing,MACHINE_BUSY);
        machine_setup(&washing,MACHINE_WASHING); online=false;
        washing_controller(); assert(!pump_on);
        online=true; washing_controller(); assert(pump_on==1);
    } else if(!strcmp(argv[1],"boot-idle")){
        machine_set_state(&washing,MACHINE_BUSY);
        machine_setup(&washing,MACHINE_WASHING);
        assert(washing.history.state==MACHINE_FREE && !washing.history.stage[0].st_pumps.c);
    } else if(!strcmp(argv[1],"boot-pending")){
        machine_request_t req={.req=true,.coins=1}; machine_set_request(MACHINE_WASHING,&req);
        machine_setup(&washing,MACHINE_WASHING);
        machine_request_guard(&washing); assert(!coin_on && !washing.history.request.req);
    } else if(!strcmp(argv[1],"offline") || !strcmp(argv[1],"locked")){
        washing.history.request.req=true;
        if(!strcmp(argv[1],"offline")) online=false;
        else washing.history.locked=true;
        machine_request_guard(&washing);
        assert(!coin_on && !washing.history.request.req);
        assert(result==(!strcmp(argv[1],"offline") ? -10 : -6));
    } else if(!strcmp(argv[1],"error")){
        for(int i=0;i<7;i++) outputs[i]=false;
        relays[0]=relays[1]=true; dryer.history.state=MACHINE_ERROR;
        bool reported=false; machine_error_guard(&dryer,&reported);
        for(int i=0;i<7;i++) assert(outputs[i]);
        assert(!relays[0] && !relays[1]);
        active=true; washing.history.state=MACHINE_BUSY;
        activate_stage_pumps(MACHINE_STAGE_1); assert(!pump_on);
    } else if(!strcmp(argv[1],"error-during-pump")){
        active=true; washing.history.state=MACHINE_BUSY; error_on_delay=true;
        activate_stage_pumps(MACHINE_STAGE_1);
        assert(pump_on==1 && pump_delay_ms==20 && !p->u[0] && outputs[2]);
    } else if(!strcmp(argv[1],"offline-during-pump") || !strcmp(argv[1],"invalid-during-pump")){
        active=true; washing.history.state=MACHINE_BUSY;
        if(!strcmp(argv[1],"offline-during-pump")) offline_on_delay=true;
        else invalid_on_delay=true;
        activate_stage_pumps(MACHINE_STAGE_1);
        assert(pump_on==1 && pump_delay_ms==20 && !p->u[0] && outputs[2]);
        assert(washing.history.state==MACHINE_ERROR);
    } else if(!strcmp(argv[1],"dongle-during-pump")){
        active=true; washing.history.state=MACHINE_BUSY; dongle_on_delay=true;
        activate_stage_pumps(MACHINE_STAGE_1);
        assert(pump_on==1 && pump_delay_ms==20 && !p->u[0] && outputs[2]);
        assert(washing.history.locked);
    } else if(!strcmp(argv[1],"submit")){
        machine_stage_t stages[NUM_OF_STAGES]={0}; stages[0].st_pumps.c=2;
        machine_request_t req={.req=true,.coins=1};
        washing.history.locked=true;
        assert(machine_submit_request(&washing,&req,stages)==MACHINE_ERR_INVALID_STATE);
        assert(p->c==1 && !washing.history.request.req);
        washing.history.locked=false; active=true;
        assert(machine_submit_request(&washing,&req,stages)==MACHINE_ERR_INVALID_STATE);
        active=false;
        assert(machine_submit_request(&washing,&req,stages)==MACHINE_OK);
        assert(p->c==2 && washing.history.request.req);
        stages[0].st_pumps.c=3;
        assert(machine_submit_request(&washing,&req,stages)==MACHINE_ERR_INVALID_STATE);
        assert(p->c==2);
    } else if(!strcmp(argv[1],"save-failure")){
        fail_write=true; assert(machine_set_stage(&washing,MACHINE_STAGE_1)!=MACHINE_OK);
        assert(washing.history.state==MACHINE_ERROR && washing.err==MACHINE_MEM_ERR);
    } else if(!strcmp(argv[1],"mutex")){
        fail_lock=true;
        assert(machine_set_stage(&washing,MACHINE_STAGE_2)==MACHINE_ERR_ALLOC_SEMPH);
        assert(washing.history.state==MACHINE_ERROR && !machine_is_free(&washing));
        assert(machine_is_locked(&washing));
    } else if(!strcmp(argv[1],"atomic-save")){
        active=true; machine_set_state(&washing,MACHINE_BUSY);
        fail_rename=true;
        assert(machine_set_stage(&washing,MACHINE_STAGE_2)!=MACHINE_OK);
        fail_rename=false; machine_setup(&washing,MACHINE_WASHING);
        assert(washing.history.state==MACHINE_BUSY && washing.history.stage_num==MACHINE_STAGE_I);
    } else if(!strcmp(argv[1],"start")){
        washing.history.request.req=true; machine_request_guard(&washing);
        assert(coin_on==1 && washing.history.state==MACHINE_BUSY && !washing.history.request.req);
    } else if(!strcmp(argv[1],"mcp-failure")){
        active=true; washing.history.state=MACHINE_BUSY; fail_mcp=true;
        activate_stage_pumps(MACHINE_STAGE_1);
        assert(washing.history.state==MACHINE_ERROR && !p->u[0]);
    } else if(!strcmp(argv[1],"off-failure")){
        fail_mcp=true; deactivate_pumps();
        assert(washing.history.state==MACHINE_ERROR && washing.err==MACHINE_IO_ERR);
    } else { assert(false); }
    printf("PASS: %s\n",argv[1]);
}
'''
TEST = TEST.replace('#include "machine.c"',
                    'struct {int state;} software_in[16];\n#include "machine.c"')
TEST = TEST.replace('IO_t software_in[DINPUTS_PIN_COUNT + AINPUTS_PIN_COUNT];\n', '')

with tempfile.TemporaryDirectory(prefix="placals-business-") as directory:
    temp = Path(directory)
    (temp / "mock.h").write_text(MOCK)
    for name in ["esp_err.h", "esp_wifi.h", "IOs.h", "get_time.h", "mqtt.h", "mqtt_services.h",
                 "freertos/FreeRTOS.h", "freertos/event_groups.h", "freertos/semphr.h"]:
        target = temp / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text('#include "mock.h"\n')
    (temp / "test.c").write_text(TEST)
    command = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
               "-Wno-unused-function", "-ffunction-sections", "-Wl,--gc-sections"]
    for path in [temp, ROOT / "lib/machine", ROOT / "lib/mcp2307", ROOT / "lib/dosing",
                 ROOT / "lib/factory_data", ROOT / "lib/fw_run", ROOT / "lib/utils"]:
        command += ["-I", str(path)]
    subprocess.run(command + [str(temp / "test.c"), "-o", str(temp / "test")], check=True)
    failures = []
    for case in ["tracking", "boot-unknown", "boot-offline", "boot-idle", "boot-pending", "offline", "locked",
                 "error", "error-during-pump", "offline-during-pump", "invalid-during-pump", "dongle-during-pump", "submit",
                 "save-failure", "mutex", "atomic-save", "start", "mcp-failure", "off-failure"]:
        work = temp / case
        work.mkdir()
        run = subprocess.run([str(temp / "test"), case], cwd=work, capture_output=True, text=True)
        if run.returncode:
            print(run.stdout + run.stderr)
            failures.append(case)
        else:
            print(run.stdout.strip().splitlines()[-1])
    if failures:
        raise SystemExit("FAIL: " + ", ".join(failures))
