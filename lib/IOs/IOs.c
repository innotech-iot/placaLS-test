#include "IOs.h"
#include "get_time.h"
#include "FreeRTOS.h"
#include "mcp23017.h"
#include "button.h"
#include "macros/macros.h"
#include "sct013.h"

#define __ios_priv_lib__ static inline

const gpio_num_t dinputs_gpio[DINPUTS_PIN_COUNT] = {
    [STAGE_1]    = GPIO_NUM_12,
    [STAGE_2]    = GPIO_NUM_13,
    [STAGE_3]    = GPIO_NUM_14,
    [STAGE_4]    = GPIO_NUM_21,
    [DONGLE_WAS] = GPIO_NUM_47,
    [DONGLE_DRY] = GPIO_NUM_48,
    [NET_BUTTON] = GPIO_NUM_4
};

const gpio_num_t outputs_gpio[OUTPUTS_PIN_COUNT] = {
    [RELAY_WAS]    = GPIO_NUM_5,
    [RELAY_DRY]    = GPIO_NUM_6,
    [LED_FEEDBACK] = GPIO_NUM_18,
    [LED_WIFI]     = GPIO_NUM_10,
    [LED_SERVER]   = GPIO_NUM_11,
    [MCP_RESET]    = GPIO_NUM_41
};

IO_t hardware_in[DINPUTS_PIN_COUNT + AINPUTS_PIN_COUNT] = __empty_mem__;
IO_t outputs[OUTPUTS_PIN_COUNT] = __empty_mem__;

IO_t software_in[DINPUTS_PIN_COUNT + AINPUTS_PIN_COUNT] = __empty_mem__;

void IN_read_task_(void *params);
__ios_priv_lib__ void check_switch_state_(bool read, int i);
__ios_priv_lib__ void OUT_set_state(int out_num, int state);

void IOs_start(){
    for(int i = 0; i < DINPUTS_PIN_COUNT; i++){
        gpio_set_direction(dinputs_gpio[i], GPIO_MODE_INPUT);

        hardware_in[i].same_state_tm   = 0;
        hardware_in[i].tm_to_switch_st = i <= STAGE_4 ? 100 : 50;
        hardware_in[i].gpio            = dinputs_gpio[i];
        hardware_in[i].state           = 0;
        hardware_in[i].act_condition   = i <= STAGE_4 ? ACTIVATE_IN_LOW : ACTIVATE_IN_HIGH;
    }

    for(int i = 0; i < OUTPUTS_PIN_COUNT; i++){
        gpio_set_direction(outputs_gpio[i], GPIO_MODE_OUTPUT);

        outputs[i].gpio          = outputs_gpio[i];
        outputs[i].state         = 0;
        outputs[i].act_condition = i == MCP_RESET ? ACTIVATE_IN_LOW : ACTIVATE_IN_HIGH;

        /** Should be start disabled */
        OUT_deactivate(i);
    }

    /** Pulse to disable MCP reset pin */
    OUT_activate(MCP_RESET);
    __delay__(10);
    OUT_deactivate(MCP_RESET);
    __delay__(10);

    if(!mcp_init(&mcp)){
        printf("fail to init MCP23017\n\n");
    }

    xTaskCreate(IN_read_task_, "IN-Read", 2048, NULL, 1, NULL);
    /** Pause to wait IOs_read_task done first readings */
    __delay__(500);
    netbtn_init();
}

void IN_read_task_(void *params){
    __loop__ {
        int curr_reads[DINPUTS_PIN_COUNT] = __empty_mem__;

        for(int i = 0; i < DINPUTS_PIN_COUNT; i++){
            curr_reads[i] = gpio_get_level(hardware_in[i].gpio) ? 1 : 0;
            /** Small debounse */
            __delay__(5);
            /** Done new read */
            int read = gpio_get_level(hardware_in[i].gpio) ? 1 : 0;

            if(read != curr_reads[i]){
                continue;
            }

            check_switch_state_(read, i);
        }

        __delay__(10);
    }
}

bool IN_is_activated(int in_num, bool read_software){
    bool activated = false;
    IN_read_state(in_num, read_software, &activated);
    return activated;
}

bool IN_read_state(int in_num, bool read_software, bool *activated){
    if(!activated || in_num < 0 || in_num >= AINPUTS_PIN_COUNT){
        return false;
    }

    if(in_num < WASHING_STATE){
        *activated = read_software ? software_in[in_num].state : hardware_in[in_num].state;
        return true;
    }

    if(read_software){
        *activated = software_in[in_num].state;
        return true;
    }

    sct013_state_t state = { 0 };
    bool valid = sct013_get_state(in_num == WASHING_STATE ? SCT013_WASHING : SCT013_DRYER, &state);
    *activated = !valid || state.active;
    return valid;
}

void OUT_activate(int out_num){
    OUT_set_state(out_num, 1);
}

void OUT_deactivate(int out_num){
    OUT_set_state(out_num, 0);
}

__ios_priv_lib__ void OUT_set_state(int out_num, int state){
    if(out_num < 0 || out_num >= OUTPUTS_PIN_COUNT){
        return;
    }

    outputs[out_num].state = state;

    int level = state
        ? outputs[out_num].act_condition
        : !outputs[out_num].act_condition;

    gpio_set_level(outputs[out_num].gpio, level);
}

__ios_priv_lib__ void check_switch_state_(bool read, int i){
    activate_t act = read == hardware_in[i].act_condition ? 1 : 0;

    if(hardware_in[i].state == act){
        hardware_in[i].same_state_tm = 0;
        return;
    }

    if(!hardware_in[i].same_state_tm){
        hardware_in[i].same_state_tm = get_tm_ms();
        return;
    }

    if(get_tm_ms() - hardware_in[i].same_state_tm >= hardware_in[i].tm_to_switch_st){
        hardware_in[i].state = act;
        hardware_in[i].same_state_tm = 0;
    }
}
