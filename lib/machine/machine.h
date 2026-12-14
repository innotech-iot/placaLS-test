#ifndef __libmachine_machine_h__
#define __libmachine_machine_h__

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "esp_err.h"

#define MAX_PUMPS_USED_PER_STAGE 7
#define NUM_OF_STAGES            4

#define MACHINE_METADATA_MAGIC_NUM    0x20771984
#define MACHINE_METADATA_LAST_VERSION 1

#define washing_setup()                 machine_setup(&washing, MACHINE_WASHING)
#define washing_set_state(STN)          machine_set_state(&washing, STN)
#define washing_set_stage_pumps(STN, P) machine_set_stage_pumps(&washing, STN, P)
#define washing_history()               machine_history(&washing)
#define washing_get_st()                washing_history().state

#define washing_is_free()               ( washing_get_st() == MACHINE_FREE  )
#define washing_is_busy()               ( washing_get_st() == MACHINE_BUSY  )
#define washing_in_err()                ( washing_get_st() == MACHINE_ERROR )

#define dryer_setup()                   machine_setup(&dryer, MACHINE_DRYER)
#define dryer_set_state(STN)            machine_set_state(&washing, STN)
#define dryer_set_stage_pumps(STN, P)   machine_set_stage_pumps(&dryer, STN, P)
#define dryer_history()                 machine_history(&dryer)
#define dryer_get_st()                  washing_history().state

typedef bool machine_bool_t;

typedef enum {
    MACHINE_WASHING,
    MACHINE_DRYER
} machine_select_t;

typedef enum {
    MACHINE_OK,
    MACHINE_ERR_OPEN_HISTORY,
    MACHINE_ERR_LOAD_HISTORY,
    MACHINE_ERR_SAVE_HISTORY,
    MACHINE_ERR_ALLOC_SEMPH,
    MACHINE_ERR_INVALID_STATE
} machine_err_t;

typedef enum {
    MACHINE_FREE,
    MACHINE_BUSY,
    MACHINE_ERROR,
} machine_st_t;

typedef enum {
    MACHINE_SYS_OK,
    MACHINE_MEM_ERR,
    MACHINE_NO_RESPONSE_FROM_WASHING,
    MACHINE_NO_RESPONSE_FROM_DRYER,
    MACHINE_CURRENT_ERR,
    MACHINE_DOSING_ERR,
    MACHINE_IO_ERR,

} machine_sys_err_t;

typedef enum {
    MACHINE_STAGE_I = -1,
    MACHINE_STAGE_1,
    MACHINE_STAGE_2,
    MACHINE_STAGE_3,
    MACHINE_STAGE_4
} machine_stage_num_t;

typedef enum {
    MACHINE_PUMP_N,
    MACHINE_PUMP_1,
    MACHINE_PUMP_2,
    MACHINE_PUMP_3,
    MACHINE_PUMP_4,
    MACHINE_PUMP_5,
    MACHINE_PUMP_6,
    MACHINE_PUMP_7
} machine_pumps_num_t;

typedef struct {
    machine_pumps_num_t p[MAX_PUMPS_USED_PER_STAGE]; /** Used pumps */
    uint8_t             r[MAX_PUMPS_USED_PER_STAGE]; /** Number of repetitions */
    uint8_t             u[MAX_PUMPS_USED_PER_STAGE]; /** Already used pumps */
    uint8_t             c;                           /** Used pumps counter */
} machine_pumps_t;

typedef struct {
    machine_pumps_t st_pumps;
} machine_stage_t;

typedef struct {
    uint32_t       epoch;
    machine_bool_t req;
    uint8_t        coins;
} machine_request_t;

typedef struct {
    machine_stage_t     stage[NUM_OF_STAGES];
    machine_stage_num_t stage_num;
    machine_st_t        state;
    machine_request_t   request;
    machine_bool_t      locked;
    uint32_t            start_oper_tm; /** Start operation timestamp */
} machine_history_t;

typedef struct {
    uint32_t magic_num;
    uint32_t version;
} machine_history_metadata_t;

typedef struct {
    machine_history_t history;
    machine_select_t  select;
    machine_sys_err_t err;
    SemaphoreHandle_t semph;
    machine_bool_t    boot_verify;
    machine_bool_t    software_mode;
} machine_t;

#ifdef __cplusplus
extern "C" {
#endif

machine_err_t machine_setup(machine_t *machine, machine_select_t select);
machine_err_t machine_set_state(machine_t *machine, machine_st_t state);
machine_err_t machine_set_stage(machine_t *machine, machine_stage_num_t stage_num);
machine_err_t machine_set_pump_used(machine_t *machine, machine_stage_num_t stage_num, uint8_t pump);

machine_err_t machine_set_stage_pumps(
    machine_t *machine, machine_stage_num_t st_num, 
    machine_pumps_t *pumps, uint8_t counter, int64_t *timers,
    uint8_t *number_of_repetitions
);

machine_err_t machine_set_locked(machine_t *machine, machine_bool_t locked);
machine_err_t machine_set_request(machine_select_t select, machine_request_t *request);
/* Validate and persist the whole MQTT request while holding the machine mutex. */
machine_err_t machine_submit_request(machine_t *machine, machine_request_t *request, const machine_stage_t *stages);

machine_bool_t machine_get_request_from_history(machine_select_t select);
machine_history_t machine_history(machine_t *machine);

bool machine_is_locked(machine_t *machine);
bool machine_is_free(machine_t *machine);
/* A saved busy cycle remains paused until a valid physical current reading. */
bool machine_verify_boot(machine_t *machine);

void machines_run();
void machines_finish();

#ifdef __cplusplus
}
#endif

extern machine_t washing;
extern machine_t dryer;

#endif // __libmachine_machine_h__
