#include "machine.h"
#include "mcp23017.h"
#include "mqtt.h"
#include "mqtt_services.h"
#include "factory_conf.h"
#include "fw_run.h"
#include "get_time.h"
#include "IOs.h"
#include "dosing.h"
#include "macros/macros.h"
#include <stdatomic.h>
#include "freertos/event_groups.h"

#define WAIT_MACHINE_TIMEOUT 15000

#define __machine_violation_guard__(machine)    \
    machine_violation_guard(machine);           \
                                                \
    if(machine_is_locked(machine)){             \
        machine_request_guard(machine);         \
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

TaskHandle_t was_task_hand = NULL;
TaskHandle_t dry_task_hand = NULL;
static atomic_bool stop_requested = false;
static EventGroupHandle_t stop_events = NULL;

__machine_priv_lib__ bool machine_delay_(int64_t ms){
    while(ms > 0 && !atomic_load(&stop_requested)){
        int64_t step = ms > 20 ? 20 : ms;
        vTaskDelay(pdMS_TO_TICKS(step) ? pdMS_TO_TICKS(step) : 1);
        ms -= step;
    }

    return !atomic_load(&stop_requested);
}

__machine_priv_lib__ void machine_violation_guard(machine_t *machine);
__machine_priv_lib__ void machine_error_guard(machine_t *machine, bool *already_err);
__machine_priv_lib__ void machine_request_guard(machine_t *machine);
__machine_priv_lib__ void machine_run_task(void *params);

__machine_priv_lib__ void washing_controller();
__machine_priv_lib__ void dryer_controller();

__machine_priv_lib__ void deactivate_pumps();
__machine_priv_lib__ void reset_machine_history(machine_t *machine);

__machine_priv_lib__ bool machines_have_error_(){
    return washing.history.state == MACHINE_ERROR || dryer.history.state == MACHINE_ERROR ||
           washing.err != MACHINE_SYS_OK || dryer.err != MACHINE_SYS_OK;
}

__machine_priv_lib__ void stop_outputs_(){
    deactivate_pumps();
    OUT_deactivate(RELAY_WAS);
    OUT_deactivate(RELAY_DRY);
}

__machine_priv_lib__ bool dosing_ready_(){
    dosing_state_t state = { 0 };
    return dosing_get_state(&state) && state.paired && state.report_valid && state.online;
}

/* Long output pulses must observe faults as well as maintenance requests. */
__machine_priv_lib__ bool machine_operation_delay_(machine_t *machine, int64_t ms){
    for(;;){
        if(atomic_load(&stop_requested) || machines_have_error_()){
            stop_outputs_();
            return false;
        }

        machine_violation_guard(machine);

        if(machine_is_locked(machine)){
            stop_outputs_();
            return false;
        }

        if(!dosing_ready_()){
            machine->err = MACHINE_DOSING_ERR;
            stop_outputs_();
            machine_set_state(machine, MACHINE_ERROR);
            return false;
        }

        if(machine->history.state == MACHINE_BUSY){
            bool active = false;
            int input = machine->select == MACHINE_WASHING ? WASHING_STATE : DRYER_STATE;

            if(!IN_read_state(input, false, &active) || !active){
                machine->err = MACHINE_CURRENT_ERR;
                stop_outputs_();
                machine_set_state(machine, MACHINE_ERROR);
                return false;
            }
        }

        if(ms <= 0){
            return true;
        }

        int64_t step = ms > 20 ? 20 : ms;

        if(!machine_delay_(step)){
            stop_outputs_();
            return false;
        }

        ms -= step;
    }
}

void machines_run(){
    atomic_store(&stop_requested, false);
    stop_events = xEventGroupCreate();

    if(!stop_events){
        atomic_store(&stop_requested, true);
        return;
    }

    washing_setup();
    dryer_setup();

    xTaskCreate(machine_run_task, "was-task", 4096, &washing, 1, &was_task_hand);
    xTaskCreate(machine_run_task, "dry-task", 4096, &dryer, 1, &dry_task_hand);
}

void machines_finish(){
#if FIRMWARE_RUN == PROD_FW

    atomic_store(&stop_requested, true);

    if(stop_events){
        EventBits_t expected = (was_task_hand ? 1 : 0) | (dry_task_hand ? 2 : 0);

        if(expected){
            xEventGroupWaitBits(stop_events, expected, pdFALSE, pdTRUE, portMAX_DELAY);
        }
    }

    deactivate_pumps();
    OUT_deactivate(RELAY_WAS);
    OUT_deactivate(RELAY_DRY);

    reset_machine_history(&washing);
    reset_machine_history(&dryer);

#endif
}

static void machine_print(const machine_t *machine){
    if(!machine){
        printf("machine: NULL\n");
        return;
    }

    printf("\n\n\n\n========== MACHINE ==========\n");

    printf("select:        %d\n", machine->select);
    printf("err:           %d\n", machine->err);
    printf("semph:         %p\n", (void *)machine->semph);
    printf("boot_verify:   %d\n", machine->boot_verify);
    printf("software_mode: %d\n", machine->software_mode);

    printf("\n---------- HISTORY ----------\n");

    printf("state:         %d\n", machine->history.state);
    printf("stage_num:     %d\n", machine->history.stage_num);
    printf("locked:        %d\n", machine->history.locked);
    printf("start_oper_tm: %lld\n", (long long)machine->history.start_oper_tm);

    printf("\nrequest:\n");
    printf("  req:         %d\n", machine->history.request.req);
    printf("  coins:       %u\n", machine->history.request.coins);

    printf("\nstages:\n");

    for(int stage = 0; stage < NUM_OF_STAGES; stage++){
        const machine_pumps_t *pumps =
            &machine->history.stage[stage].st_pumps;

        printf("  stage[%d]:\n", stage + 1);
        printf("    counter:   %u\n", pumps->c);

        printf("    pumps:     [");
        for(int i = 0; i < MAX_PUMPS_USED_PER_STAGE; i++){
            printf("%d", pumps->p[i]);

            if(i < MAX_PUMPS_USED_PER_STAGE - 1){
                printf(", ");
            }
        }
        printf("]\n");

        printf("    repetitions: [");
        for(int i = 0; i < MAX_PUMPS_USED_PER_STAGE; i++){
            printf("%u", pumps->r[i]);

            if(i < MAX_PUMPS_USED_PER_STAGE - 1){
                printf(", ");
            }
        }
        printf("]\n");

        printf("    used:      [");
        for(int i = 0; i < MAX_PUMPS_USED_PER_STAGE; i++){
            printf("%u", pumps->u[i]);

            if(i < MAX_PUMPS_USED_PER_STAGE - 1){
                printf(", ");
            }
        }
        printf("]\n");
    }

    printf("=============================\n\n\n\n\n");
}

__machine_priv_lib__ void machine_run_task(void *params){
    machine_t *machine = (machine_t*)params;

    bool already_err = machine->history.state == MACHINE_ERROR;
    machine_controller_t machine_ctrl_fn = __machine_is_washing__() ? washing_controller : dryer_controller;

    int64_t time_to_print_machine_status = 0;

    __loop__ {
        if(atomic_load(&stop_requested)){
            xEventGroupSetBits(stop_events, machine->select == MACHINE_WASHING ? 1 : 2);
            vTaskSuspend(NULL);
            continue;
        }

        if(!machine_delay_(3000)){
            continue;
        }

        if(get_tm_ms() - time_to_print_machine_status >= 5000){
            // machine_print(machine);
            time_to_print_machine_status = get_tm_ms();
        }

        /** Machine's state is ERROR */
        __machine_error_guard__(machine);

        /** If the machine's dongle is not detected, mark the machine as tampered with */
        __machine_violation_guard__(machine);

        if(machines_have_error_()){
            stop_outputs_();
            continue;
        }

        if(!machine_verify_boot(machine)){
            if(__machine_is_washing__()){
                deactivate_pumps();
            }

            continue;
        }

        /** Checks whether the machine has been requested */
        __machine_request_guard__(machine);

        if(!atomic_load(&stop_requested)){
            machine_ctrl_fn();
        }
    }
}

__machine_priv_lib__ void machine_violation_guard(machine_t *machine){
    digital_inputs_num_t in_num = __machine_is_washing__() ? DONGLE_WAS : DONGLE_DRY;

    if(!IN_is_activated(in_num, machine->software_mode) && !machine_is_locked(machine)){
        OUT_deactivate(__machine_is_washing__() ? RELAY_WAS : RELAY_DRY);

        if(__machine_is_washing__()){
            deactivate_pumps();
        }

        machine_set_locked(machine, true);
        mqtt_monitor_request_status_update();
    }
}

__machine_priv_lib__ void machine_error_guard(machine_t *machine, bool *already_err){
    if(machine->err != MACHINE_SYS_OK){
        machine->history.state = MACHINE_ERROR;
    }

    if(machines_have_error_()){
        stop_outputs_();
    }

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
    bool failed = false;

    for(int i = 0; i < 7; i++){
        if(!mcp_write(&mcp, (mcp_gpio_num_t)i, true)){
            failed = true;
        }
        __delay__(10);
    }

    if(failed && washing.err == MACHINE_SYS_OK){
        washing.err = MACHINE_IO_ERR;
        OUT_deactivate(RELAY_WAS);
        OUT_deactivate(RELAY_DRY);
        machine_set_state(&washing, MACHINE_ERROR);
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

    bool active = false;

    if(atomic_load(&stop_requested) || machines_have_error_() || washing.history.state != MACHINE_BUSY ||
       washing.history.locked || !machine_verify_boot(&washing) || !dosing_ready_() ||
       !IN_read_state(WASHING_STATE, false, &active) || !active){
        deactivate_pumps();
        return;
    }

    machine_stage_t *stage = &washing.history.stage[stage_num - MACHINE_STAGE_1];
    machine_pumps_t *pumps = &stage->st_pumps;

    for(uint8_t i = 0; i < pumps->c; i++){
        if(atomic_load(&stop_requested)){
            return;
        }

        machine_pumps_num_t pump = pumps->p[i];

        if(pump < MACHINE_PUMP_1 || pump > MACHINE_PUMP_7 || pumps->u[i]){
            continue;
        }

        deactivate_pumps();

        if(atomic_load(&stop_requested)){
            return;
        }
        mcp_gpio_num_t gpio = machine_pump_to_gpio(pump);

        if(!machine_operation_delay_(&washing, 0)){
            return;
        }

        /*
         * LOW = pump ON
         */
        if(!mcp_write(&mcp, gpio, false)){
            washing.err = MACHINE_IO_ERR;
            stop_outputs_();
            machine_set_state(&washing, MACHINE_ERROR);
            return;
        }

        int64_t timer = factory_file.conf.machines.washing.pumps.activation_time[pump - MACHINE_PUMP_1];
        int64_t duration = timer * pumps->r[i];

        if(duration <= 0){
            duration = 1000;
        }

        bool completed = machine_operation_delay_(&washing, duration);

        /*
         * HIGH = pump OFF
         */
        if(!mcp_write(&mcp, gpio, true)){
            washing.err = MACHINE_IO_ERR;
            stop_outputs_();
            machine_set_state(&washing, MACHINE_ERROR);
            return;
        }

        if(!completed){
            return;
        }

        if(machine_set_pump_used(&washing, stage_num, i) != MACHINE_OK){
            stop_outputs_();
            return;
        }
    }
}

__machine_priv_lib__ bool insert_coins(machine_t *machine){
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
        if(atomic_load(&stop_requested)){
            return false;
        }

        if(!machine_operation_delay_(machine, 0)){
            return false;
        }

        OUT_activate(out_num);
        bool completed = machine_operation_delay_(machine, pulse_high);
        OUT_deactivate(out_num);

        if(!completed){
            return false;
        }
        
        if(machine->select == MACHINE_DRYER && coins > 1){
            if(!machine_operation_delay_(machine, pulse_low)){
                return false;
            }
        }
    }

    return true;
}

__machine_priv_lib__ bool wait_machine_busy_signal(machine_t *machine){
    int in_num = machine->select == MACHINE_WASHING ? WASHING_STATE : DRYER_STATE;
    int64_t start = get_tm_ms();
    bool active = false;

    while(!IN_read_state(in_num, machine->software_mode, &active) || !active){
        if(atomic_load(&stop_requested) || machines_have_error_() || machine_is_locked(machine)){
            return false;
        }
        if(get_tm_ms() - start >= WAIT_MACHINE_TIMEOUT){
            return false;
        }

        machine_delay_(500);
    }

    return true;
}

__machine_priv_lib__ void machine_request_guard(machine_t *machine){
    if(atomic_load(&stop_requested) || !machine->history.request.req){
        // printf("no request\n");
        return;
    }

    machine_request_t rst_req = { 0 };

    int result = 0;
    dosing_state_t dosing = { 0 };

    if(machine->history.locked){
        result = -6;
    }
    else if(machine->history.state != MACHINE_FREE || machines_have_error_() || !machine_is_free(machine)){
        result = -3;
    }
    else if(!dosing_get_state(&dosing) || !dosing.paired){
        result = -9;
    }
    else if(!dosing.report_valid || !dosing.online){
        result = -10;
    }

    if(result){
        machine_set_request(machine->select, &rst_req);
        char tx_buf[32] = { 0 };
        snprintf(tx_buf, sizeof(tx_buf), "{'result': %d}", result);
        mqtt_publish(tx_buf, MQTT_ACTION_RES_TOPIC);
        return;
    }

    /* Keep the pending flag until BUSY is saved, rejecting concurrent commands. */
    if(!insert_coins(machine)){
        return;
    }

    bool busy = wait_machine_busy_signal(machine);

    if(atomic_load(&stop_requested) || machines_have_error_()){
        stop_outputs_();
        return;
    }

    if(busy){
        printf("==================sucesso\n\n");
        machine->history.stage_num = MACHINE_STAGE_I;

        if(machine_set_state(machine, MACHINE_BUSY) != MACHINE_OK){
            stop_outputs_();
            return;
        }

        char tx_buf[] = "{'result': 0}";
        mqtt_publish(tx_buf, MQTT_ACTION_RES_TOPIC);

        __delay__(200);
        mqtt_monitor_request_status_update();
        return;
    }

    reset_machine_history(machine);
    printf("==============machine not response\n\n");

    char tx_buf[] = "{'result': -5}";
    mqtt_publish(tx_buf, MQTT_ACTION_RES_TOPIC);
}

__machine_priv_lib__ void washing_controller(){
    static machine_stage_num_t last_stage;
    static bool initialized = false;

    if(!machine_verify_boot(&washing) || machines_have_error_()){
        stop_outputs_();
        return;
    }

    // printf("\n\nrunning washing_controller\n\n");

    if(!initialized){
        printf("\n\n!initialized\n\n");
        last_stage = washing.history.stage_num;
        initialized = true;
    }

    if(washing.history.state != MACHINE_BUSY){
        // printf("\n\n!MACHINE_BUSY\n\n");
        deactivate_pumps();
        return;
    }

    bool stages[NUM_OF_STAGES] = { 0 };

    for(int i = 0; i < NUM_OF_STAGES; i++){
        stages[i] = IN_is_activated(
            (digital_inputs_num_t)i,
            washing.software_mode
        );

        if(stages[i]){
            printf("\n\nstages[i] is 1\n\n");
        }

        else {
            printf("\n\nstages[i] is 0\n\n");
        }
    }

    uint8_t number_of_stages_on = num_of_activates_stages(stages);
    printf("\n\nnumber_of_stages_on: %d\n\n", number_of_stages_on);

    if(number_of_stages_on > 1){
        deactivate_pumps();
        return;
    }

    machine_stage_num_t curr_stage = (machine_stage_num_t)get_stage_activated(stages);
    printf("\n\ncurr_stage: %d\n\n", curr_stage);

    if(curr_stage == last_stage){
        printf("\n\ncurr_stage == last_stage\n\n");
        activate_stage_pumps(curr_stage);
    }

    else {
        printf("\n\ncurr_stage != last_stage\n\n");
        if(machine_set_stage(&washing, curr_stage) != MACHINE_OK){
            stop_outputs_();
            return;
        }
        activate_stage_pumps(curr_stage);
        last_stage = curr_stage;

        mqtt_monitor_request_status_update();
    }

    if(curr_stage == MACHINE_STAGE_4){
        printf("\n\ncurr_stage == MACHINE_STAGE_4\n\n");
        if(machine_is_free(&washing)){
            reset_machine_history(&washing);
            mqtt_monitor_request_status_update();
            last_stage = MACHINE_STAGE_I;
        }
    }
}

__machine_priv_lib__ void dryer_controller(){
    if(machines_have_error_()){
        stop_outputs_();
        return;
    }

    if(!machine_verify_boot(&dryer)){
        return;
    }
    printf("\n\nrunning dryer_controller\n\n");

    if(dryer.history.state != MACHINE_BUSY){
        printf("\n\ndryer not is busy\n\n");
        return;
    }

    if(machine_is_free(&dryer)){
        printf("\n\ndryer is free. reseting...\n\n");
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
