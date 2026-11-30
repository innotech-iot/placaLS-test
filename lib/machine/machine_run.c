#include "machine.h"
#include "mcp23017.h"
#include "mqtt.h"
#include "mqtt_services.h"
#include "factory_conf.h"
#include "get_time.h"
#include "IOs.h"
#include "macros/macros.h"

#define WAIT_MACHINE_TIMEOUT 30000

#define __machine_violation_guard__(machine)    \
    machine_violation_guard(machine);           \
                                                \
    if(machine_is_locked(machine)){             \
        continue;                               \
    }

#define __machine_error_guard__(machine)            \
    machine_error_guard(machine, &already_err);     \
                                                    \
    if(machine->history.state == MACHINE_ERROR){    \
        continue;                                   \
    }

#define __machine_request_guard__(machine)    \
    machine_request_guard(machine);

#define __machine_controller__(machine)

#define __machine_is_washing__() ( machine->select == MACHINE_WASHING )

#define __machine_priv_lib__ static inline

typedef void (*machine_controller_t)(void);

__machine_priv_lib__ void machine_violation_guard(machine_t *machine);
__machine_priv_lib__ void machine_error_guard(machine_t *machine, bool *already_err);
__machine_priv_lib__ void machine_request_guard(machine_t *machine);
__machine_priv_lib__ void machine_run_task(void *params);

__machine_priv_lib__ void washing_controller();
__machine_priv_lib__ void dryer_controller();

__machine_priv_lib__ void deactivate_pumps();
__machine_priv_lib__ void reset_machine_history(machine_t *machine);

void machines_run(){
    washing_setup();
    dryer_setup();

    xTaskCreate(machine_run_task, "was-task", 4096, &washing, 1, NULL);
    xTaskCreate(machine_run_task, "dry-task", 4096, &dryer, 1, NULL);
}

__machine_priv_lib__ void machine_run_task(void *params){
    machine_t *machine = (machine_t*)params;

    bool already_err = machine->history.state == MACHINE_ERROR;
    machine_controller_t machine_ctrl_fn = __machine_is_washing__() ? washing_controller : dryer_controller;

    __loop__ {
        __delay__(10);

        /** If the machine's dongle is not detected, mark the machine as tampered with */
        __machine_violation_guard__(machine);

        /** Machine's state is ERROR */
        __machine_error_guard__(machine);

        /** Checks whether the machine has been requested */
        __machine_request_guard__(machine);

        machine_ctrl_fn();
    }
}

__machine_priv_lib__ void machine_violation_guard(machine_t *machine){
    digital_inputs_num_t in_num = __machine_is_washing__() ? DONGLE_WAS : DONGLE_DRY;

    if(!IN_is_activated(in_num, machine->software_mode) && !machine_is_locked(machine)){
        machine_set_locked(machine, true);

        if(__machine_is_washing__()){
            deactivate_pumps();
        }

        mqtt_monitor_request_status_update();
    }
}

__machine_priv_lib__ void machine_error_guard(machine_t *machine, bool *already_err){
    if(machine->history.state != MACHINE_ERROR){
        *already_err = false;
        return;
    }

    if(!(*already_err)){
        mqtt_monitor_request_status_update();
        *already_err = true;
    }
}

__machine_priv_lib__ void deactivate_pumps(){
    for(int i = 0; i < 7; i++){
        mcp_write(&mcp, (mcp_gpio_num_t)i, true);
        __delay__(10);
    }
}

__machine_priv_lib__ uint8_t num_of_activates_stages(bool *stages){
    uint8_t num = 0;

    for(int i = 0; i < NUM_OF_STAGES; i++){
        if(stages[i]){
            num++;
        }
    }

    return num;
}

__machine_priv_lib__ int get_stage_activated(bool *stages){
    for(int i = 0; i < 4; i++){
        if(stages[i]){
            return i;
        }
    }

    return -1;
}

__machine_priv_lib__ mcp_gpio_num_t machine_pump_to_gpio(machine_pumps_num_t pump){
    if(pump < MACHINE_PUMP_1 || pump > MACHINE_PUMP_7){
        return MCP_GPIO_NUM_0x0;
    }

    return (mcp_gpio_num_t)(pump - MACHINE_PUMP_1);
}

__machine_priv_lib__ void activate_stage_pumps(machine_stage_num_t stage_num){
    if(stage_num < MACHINE_STAGE_1 || stage_num > MACHINE_STAGE_4){
        return;
    }

    machine_stage_t *stage = &washing.history.stage[stage_num - MACHINE_STAGE_1];
    machine_pumps_t *pumps = &stage->st_pumps;

    for(uint8_t i = 0; i < pumps->c; i++){
        machine_pumps_num_t pump = pumps->p[i];

        if(pump < MACHINE_PUMP_1 || pump > MACHINE_PUMP_7 || pumps->u[i]){
            continue;
        }

        /*
         * Garante que nenhuma outra bomba permaneça ligada.
         */
        deactivate_pumps();
        mcp_gpio_num_t gpio = machine_pump_to_gpio(pump);

        /*
         * LOW = pump ON
         */
        mcp_write(&mcp, gpio, false);
        int64_t duration = (int64_t)pumps->t[i] * pumps->r[i];

        if(duration <= 0){
            duration = 1000;
        }

        __delay__(duration);

        /*
         * HIGH = pump OFF
         */
        mcp_write(&mcp, gpio, true);

        /*
         * Só marca como usada depois que terminou.
         *
         * Se o ESP reiniciar durante o __delay__(),
         * essa bomba continuará marcada como não usada
         * e será executada novamente após o reboot.
         */
        machine_set_pump_used(&washing, stage_num, i);
    }
}

__machine_priv_lib__ void insert_coins(machine_t *machine){
    int out_num = machine->select == MACHINE_WASHING ? RELAY_WAS : RELAY_DRY;
    uint8_t coins = machine->history.request.coins;

    uint32_t pulse_high = machine->select == MACHINE_WASHING                ?
        factory_file.conf.machines.washing.insert_coin_conf.pulse_ms.high   :
        factory_file.conf.machines.dryer.insert_coin_conf.pulse_ms.high;

    uint32_t pulse_low = machine->select == MACHINE_WASHING                 ?
        factory_file.conf.machines.washing.insert_coin_conf.pulse_ms.low    :
        factory_file.conf.machines.dryer.insert_coin_conf.pulse_ms.low;

    if(coins > 1){
        if(machine->select == MACHINE_WASHING){
            coins = 1;
        }

        else {
            if(coins > 4){
                coins = 4;
            }
        }
    }

    else {
        coins = 1;
    }

    for(int i = 0; i < coins; i++){
        OUT_activate(out_num);
        __delay__(pulse_high);
        OUT_deactivate(out_num);
        
        if(machine->select == MACHINE_DRYER && coins > 1){
            __delay__(pulse_low);
        }
    }
}

__machine_priv_lib__ bool wait_machine_busy_signal(machine_t *machine){
    int in_num = machine->select == MACHINE_WASHING ? WASHING_STATE : DRYER_STATE;
    int64_t start = get_tm_ms();

    while(!IN_is_activated(in_num, machine->software_mode)){
        if(get_tm_ms() - start >= WAIT_MACHINE_TIMEOUT){
            return false;
        }

        __delay__(500);
    }

    return true;
}

__machine_priv_lib__ void machine_request_guard(machine_t *machine){
    if(!machine->history.request.req){
        return;
    }

    if(machine->history.state != MACHINE_FREE){
        char tx_buf[] = "{'result': -3}";
        mqtt_publish(tx_buf, MQTT_ACTION_RES_TOPIC);
        return;
    }

    insert_coins(machine);

    if(wait_machine_busy_signal(machine)){
        machine->history.stage_num = MACHINE_STAGE_I;

        char tx_buf[] = "{'result': 0}";
        mqtt_publish(tx_buf, MQTT_ACTION_RES_TOPIC);

        __delay__(200);
        mqtt_monitor_request_status_update();
        machine_set_state(machine, MACHINE_BUSY);

        return;
    }

    reset_machine_history(machine);

    char tx_buf[] = "{'result': -5}";
    mqtt_publish(tx_buf, MQTT_ACTION_RES_TOPIC);
}

__machine_priv_lib__ void washing_controller(){
    static machine_stage_num_t last_stage;
    static bool initialized = false;

    if(!initialized){
        last_stage = washing.history.stage_num;
        initialized = true;
    }

    if(washing.history.state != MACHINE_BUSY){
        deactivate_pumps();
        return;
    }

    bool stages[NUM_OF_STAGES] = { 0 };

    for(int i = 0; i < NUM_OF_STAGES; i++){
        stages[i] = IN_is_activated(
            (digital_inputs_num_t)i,
            washing.software_mode
        );
    }

    uint8_t number_of_stages_on = num_of_activates_stages(stages);

    if(number_of_stages_on > 1){
        deactivate_pumps();
        return;
    }

    machine_stage_num_t curr_stage = (machine_stage_num_t)get_stage_activated(stages);

    if(curr_stage == last_stage){
        activate_stage_pumps(curr_stage);
    }

    else {
        machine_set_stage(&washing, curr_stage);
        activate_stage_pumps(curr_stage);
        last_stage = curr_stage;

        mqtt_monitor_request_status_update();
    }

    if(curr_stage == MACHINE_STAGE_4){
        if(machine_is_free(&washing)){
            reset_machine_history(&washing);
            mqtt_monitor_request_status_update();
            last_stage = MACHINE_STAGE_I;
        }
    }
}

__machine_priv_lib__ void dryer_controller(){
    if(dryer.history.state != MACHINE_BUSY){
        return;
    }

    if(machine_is_free(&dryer)){
        reset_machine_history(&dryer);
        mqtt_monitor_request_status_update();
    }
}

__machine_priv_lib__ void reset_machine_history(machine_t *machine){
    __rstmem__(machine->history.stage, sizeof(machine->history.stage));
    __rstmem__(&machine->history.request, sizeof(machine->history.request));

    machine->history.stage_num = MACHINE_STAGE_I;
    machine->history.start_oper_tm = 0;

    machine_set_state(machine, MACHINE_FREE);
}
