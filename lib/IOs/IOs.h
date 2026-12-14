#ifndef __libios_ios_h__
#define __libios_ios_h__

#include <stdint.h>
#include <stdbool.h>
#include "driver/gpio.h"

typedef uint8_t activate_t;

#define ACTIVATE_IN_HIGH true
#define ACTIVATE_IN_LOW  false

typedef enum {
    STAGE_1,
    STAGE_2,
    STAGE_3,
    STAGE_4,
    DONGLE_WAS,
    DONGLE_DRY,
    NET_BUTTON,
    DINPUTS_PIN_COUNT
} digital_inputs_num_t;

typedef enum {
    WASHING_STATE = DINPUTS_PIN_COUNT,
    DRYER_STATE,
    AINPUTS_PIN_COUNT
} analog_inputs_num_t;

typedef enum {
    RELAY_WAS = 0,
    RELAY_DRY,
    LED_FEEDBACK,
    LED_WIFI,
    LED_SERVER,
    MCP_RESET,
    OUTPUTS_PIN_COUNT
} outputs_num_t;

typedef struct {
    int64_t    same_state_tm;
    int64_t    tm_to_switch_st;
    gpio_num_t gpio;
    activate_t state;
    activate_t act_condition;
    uint16_t   analog_act_condition;
} IO_t;

#ifdef __cplusplus
extern "C" {
#endif

void IOs_start();
bool IN_is_activated(int in_num, bool read_software);
/* Return validity and copy the active state from the same measurement. */
bool IN_read_state(int in_num, bool read_software, bool *activated);

void OUT_activate(int out_num);
void OUT_deactivate(int out_num);

#ifdef __cplusplus
}
#endif

extern IO_t software_in[DINPUTS_PIN_COUNT + AINPUTS_PIN_COUNT];

#endif // __libios_ios_h__
