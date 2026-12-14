#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "machine.h"
#include "IOs.h"
#include "dosing.h"
#include "macros/macros.h"

#define PATH_SIZE sizeof("/lfs/machine/washing/history/metadata.bin")

#define __machine_priv_lib__ static inline

#define __machine_lock__() machine_lock_(machine)

#define __machine_unlock__()                \
    do {                                    \
        if(machine->semph){                 \
            xSemaphoreGive(machine->semph); \
        }                                   \
    } while(0)

__machine_priv_lib__ machine_err_t format_history_(machine_select_t select);
__machine_priv_lib__ machine_err_t load_history_metadata__bin_(machine_select_t select);
__machine_priv_lib__ machine_err_t load_history_history__bin_(machine_t *machine, machine_select_t select);
__machine_priv_lib__ machine_err_t save_history_history__bin_(machine_history_t *history, machine_select_t select);
__machine_priv_lib__ machine_err_t save_machine_(machine_t *machine);
__machine_priv_lib__ void create_path_(const char *dirname, machine_select_t select);

__machine_priv_lib__ bool machine_lock_(machine_t *machine){
    if(!machine->semph || xSemaphoreTake(machine->semph, pdMS_TO_TICKS(5000)) != pdTRUE){
        machine->err = MACHINE_MEM_ERR;
        machine->history.state = MACHINE_ERROR;
        return false;
    }

    return true;
}

machine_t washing = __empty_mem__;
machine_t dryer = __empty_mem__;

machine_err_t machine_setup(machine_t *machine, machine_select_t select){
    memset(machine, 0, sizeof(*machine));
    machine->select = select;
    machine_err_t err = load_history_metadata__bin_(select);

    if(err){
        machine->history.state = MACHINE_ERROR;
        machine->err = MACHINE_MEM_ERR;
        return err;
    }

    err = load_history_history__bin_(machine, select);

    machine->software_mode = false;

    machine->history.state = err ? MACHINE_ERROR : machine->history.state;
    machine->err = err ? MACHINE_MEM_ERR : MACHINE_SYS_OK;
    software_in[machine == &washing ? DONGLE_WAS : DONGLE_DRY].state = 1;

    machine->semph = xSemaphoreCreateMutex();
    if(!machine->semph){
        machine->history.state = MACHINE_ERROR;
        machine->err = MACHINE_MEM_ERR;
        return MACHINE_ERR_ALLOC_SEMPH;
    }

    /* Pending commands are never replayed after a reboot. */
    if(machine->history.request.req){
        __rstmem__(&machine->history.request, sizeof(machine->history.request));
        err = save_machine_(machine);
    }

    machine->boot_verify = machine->history.state == MACHINE_BUSY;
    machine_verify_boot(machine);
    return err;
}

bool machine_verify_boot(machine_t *machine){
    if(!machine->boot_verify){
        return true;
    }

    bool active = false;
    int input = machine->select == MACHINE_WASHING ? WASHING_STATE : DRYER_STATE;

    if(!IN_read_state(input, false, &active)){
        return false;
    }

    machine->boot_verify = false;

    if(!active){
        __rstmem__(machine->history.stage, sizeof(machine->history.stage));
        __rstmem__(&machine->history.request, sizeof(machine->history.request));
        machine->history.stage_num = MACHINE_STAGE_I;
        machine->history.start_oper_tm = 0;
        return machine_set_state(machine, MACHINE_FREE) == MACHINE_OK;
    }

    return true;
}

machine_err_t machine_set_stage(machine_t *machine, machine_stage_num_t stage_num){
    if(!__machine_lock__()){
        return MACHINE_ERR_ALLOC_SEMPH;
    }

    machine->history.stage_num = stage_num;
    machine_err_t err = save_machine_(machine);

    if(err){
        machine->err = MACHINE_MEM_ERR;
        __machine_unlock__();
        return err;
    }

    __machine_unlock__();
    return MACHINE_OK;
}

machine_err_t machine_set_state(machine_t *machine, machine_st_t state){
    if(!__machine_lock__()){
        return MACHINE_ERR_ALLOC_SEMPH;
    }

    if(state == MACHINE_BUSY && machine->history.state == MACHINE_FREE){
        __rstmem__(&machine->history.request, sizeof(machine->history.request));
    }

    machine->history.state = state;
    machine_err_t err = save_machine_(machine);

    if(err){
        machine->err = MACHINE_MEM_ERR;
        __machine_unlock__();
        return err;
    }

    __machine_unlock__();
    return MACHINE_OK;
}

machine_err_t machine_set_stage_pumps(
    machine_t *machine, machine_stage_num_t st_num, 
    machine_pumps_t *pumps, uint8_t counter, int64_t *timers,
    uint8_t *number_of_repetitions
){
    if(!__machine_lock__()){
        return MACHINE_ERR_ALLOC_SEMPH;
    }

    memset(machine->history.stage[st_num].st_pumps.p, MACHINE_PUMP_N, sizeof(machine_pumps_num_t[MAX_PUMPS_USED_PER_STAGE]));
    machine->history.stage[st_num].st_pumps.c = counter;
    memcpy(machine->history.stage[st_num].st_pumps.p, pumps, counter * sizeof(machine_pumps_num_t));

    machine_err_t err = save_machine_(machine);

    if(err){
        machine->err = MACHINE_MEM_ERR;
        __machine_unlock__();
        return err;
    }

    __machine_unlock__();
    return MACHINE_OK;
}

machine_err_t machine_set_pump_used(machine_t *machine, machine_stage_num_t stage_num, uint8_t pump){
    if(!__machine_lock__()){
        return MACHINE_ERR_ALLOC_SEMPH;
    }
    machine->history.stage[stage_num].st_pumps.u[pump] = 1;

    machine_err_t err = save_machine_(machine);

    if(err){
        machine->err = MACHINE_MEM_ERR;
        __machine_unlock__();
        return err;
    }

    __machine_unlock__();
    return MACHINE_OK;
}

machine_err_t machine_set_request(machine_select_t select, machine_request_t *request){
    machine_t *machine = select == MACHINE_WASHING ? &washing : &dryer;
    if(!__machine_lock__()){
        return MACHINE_ERR_ALLOC_SEMPH;
    }

    machine->history.request.req = request->req;
    machine->history.request.coins = request->coins;

    machine_err_t err = save_machine_(machine);
    __machine_unlock__();

    return err;
}

machine_err_t machine_submit_request(machine_t *machine, machine_request_t *request, const machine_stage_t *stages){
    if(!__machine_lock__()){
        return MACHINE_ERR_ALLOC_SEMPH;
    }

    dosing_state_t dosing = { 0 };
    int input = machine->select == MACHINE_WASHING ? WASHING_STATE : DRYER_STATE;

    if(machine->history.state != MACHINE_FREE || machine->history.locked || machine->history.request.req ||
       washing.history.state == MACHINE_ERROR || dryer.history.state == MACHINE_ERROR ||
       washing.err != MACHINE_SYS_OK || dryer.err != MACHINE_SYS_OK ||
       IN_is_activated(input, false) || !dosing_get_state(&dosing) || !dosing.paired ||
       !dosing.report_valid || !dosing.online){
        __machine_unlock__();
        return MACHINE_ERR_INVALID_STATE;
    }

    if(stages){
        memcpy(machine->history.stage, stages, sizeof(machine->history.stage));
    }

    machine->history.request = *request;
    machine_err_t err = save_machine_(machine);
    __machine_unlock__();
    return err;
}

machine_bool_t machine_get_request_from_history(machine_select_t select){
    machine_t *machine = select == MACHINE_WASHING ? &washing : &dryer;
    if(!__machine_lock__()){
        return true;
    }

    machine_bool_t req = machine->history.request.req;
    __machine_unlock__();

    return req;
}

machine_history_t machine_history(machine_t *machine){
    if(!__machine_lock__()){
        machine_history_t failed = { 0 };
        failed.state = MACHINE_ERROR;
        failed.locked = true;
        return failed;
    }
    machine_history_t h_copy;
    memcpy(&h_copy, &machine->history, sizeof(h_copy));
    __machine_unlock__();

    return h_copy;
}

bool machine_is_locked(machine_t *machine){
    if(!__machine_lock__()){
        return true;
    }
    bool locked = machine->history.locked;
    __machine_unlock__();

    return locked;
}

bool machine_is_free(machine_t *machine){
    if(!__machine_lock__()){
        return false;
    }
    bool free = !IN_is_activated(machine->select == MACHINE_WASHING ? WASHING_STATE : DRYER_STATE, machine->software_mode);
    __machine_unlock__();

    return free;
}

machine_err_t machine_set_locked(machine_t *machine, machine_bool_t locked){
    if(!__machine_lock__()){
        return MACHINE_ERR_ALLOC_SEMPH;
    }
    machine->history.locked = locked;
    machine_err_t err = save_machine_(machine);

    if(err){
        machine->err = MACHINE_MEM_ERR;
        __machine_unlock__();
        return err;
    }

    __machine_unlock__();
    return MACHINE_OK;
}

__machine_priv_lib__ machine_err_t load_history_metadata__bin_(machine_select_t select){
    char path[PATH_SIZE] = __empty_mem__;

    sprintf(path, "/lfs/machine/%s/history/metadata.bin", select == MACHINE_WASHING ? "washing" : "dryer");
    FILE *history_metadata_bin = fopen(path, "rb");

    if(!history_metadata_bin){
        return format_history_(select);
    }

    machine_history_metadata_t metadata = __empty_mem__;
    size_t nread = fread(&metadata, sizeof(metadata), 1, history_metadata_bin);

    fclose(history_metadata_bin);

    if(
        nread != 1                                       ||
        metadata.magic_num != MACHINE_METADATA_MAGIC_NUM ||
        metadata.version != MACHINE_METADATA_LAST_VERSION
    ){
        return format_history_(select);
    }

    return MACHINE_OK;
}

__machine_priv_lib__ machine_err_t load_history_history__bin_(machine_t *machine, machine_select_t select){
    char path[PATH_SIZE] = __empty_mem__;
    sprintf(path, "/lfs/machine/%s/history/history.bin", select == MACHINE_WASHING ? "washing" : "dryer");

    FILE *history_bin = fopen(path, "rb");

    if(!history_bin){
        return MACHINE_ERR_OPEN_HISTORY;
    }

    memset(&machine->history, 0, sizeof(machine->history));
    size_t nread = fread(&machine->history, sizeof(machine_history_t), 1, history_bin);
    fclose(history_bin);

    return nread != 1 ? MACHINE_ERR_LOAD_HISTORY : MACHINE_OK;
}

__machine_priv_lib__ machine_err_t save_machine_(machine_t *machine){
    machine_err_t err = save_history_history__bin_(&machine->history, machine->select);

    if(err){
        machine->err = MACHINE_MEM_ERR;
        machine->history.state = MACHINE_ERROR;
    }

    return err;
}

__machine_priv_lib__ machine_err_t save_history_history__bin_(machine_history_t *history, machine_select_t select){
    char path[PATH_SIZE] = __empty_mem__;
    char temp_path[PATH_SIZE] = __empty_mem__;
    sprintf(path, "/lfs/machine/%s/history/history.bin", select == MACHINE_WASHING ? "washing" : "dryer");
    sprintf(temp_path, "/lfs/machine/%s/history/history.tmp", select == MACHINE_WASHING ? "washing" : "dryer");

    FILE *history_bin = fopen(temp_path, "wb");

    if(!history_bin){
        return MACHINE_ERR_OPEN_HISTORY;
    }

    size_t nwritten = fwrite(history, sizeof(*history), 1, history_bin);
    int closed = fclose(history_bin);

    if(nwritten != 1 || closed || rename(temp_path, path)){
        remove(temp_path);
        return MACHINE_ERR_SAVE_HISTORY;
    }

    return MACHINE_OK;
}

__machine_priv_lib__ machine_err_t format_history_(machine_select_t select){
    char path[PATH_SIZE] = __empty_mem__;
    sprintf(path, "/lfs/machine/%s/history/history.bin", select == MACHINE_WASHING ? "washing" : "dryer");

    FILE *history_bin = fopen(path, "wb");

    if(!history_bin){
        create_path_("history", select);
        history_bin = fopen(path, "wb");

        if(!history_bin){
            return MACHINE_ERR_OPEN_HISTORY;
        }
    }

    machine_history_t history = __empty_mem__;
    history.stage_num = MACHINE_STAGE_I;
    
    size_t nwritten = fwrite(&history, sizeof(history), 1, history_bin);
    fclose(history_bin);

    if(nwritten != 1){
        return MACHINE_ERR_SAVE_HISTORY;
    }

    sprintf(path, "/lfs/machine/%s/history/metadata.bin", select == MACHINE_WASHING ? "washing" : "dryer");
    FILE *history_metadata_bin = fopen(path, "wb");

    if(!history_metadata_bin){
        return MACHINE_ERR_OPEN_HISTORY;
    }

    machine_history_metadata_t metadata = {
        .magic_num = MACHINE_METADATA_MAGIC_NUM,
        .version   = MACHINE_METADATA_LAST_VERSION
    };

    nwritten = fwrite(&metadata, sizeof(metadata), 1, history_metadata_bin);
    fclose(history_metadata_bin);

    return nwritten != 1 ? MACHINE_ERR_SAVE_HISTORY : MACHINE_OK;
}

__machine_priv_lib__ void create_path_(const char *dirname, machine_select_t select){
    mkdir("/lfs/machine", 0777);

    const char *machine = select == MACHINE_WASHING ? "washing" : "dryer";
    char dir[PATH_SIZE] = __empty_mem__;

    sprintf(dir, "/lfs/machine/%s", machine);
    mkdir(dir, 0777);

    sprintf(dir, "/lfs/machine/%s/%s", machine, dirname);
    mkdir(dir, 0777);
}

#undef PATH_SIZE
#undef __machine_priv_lib__
