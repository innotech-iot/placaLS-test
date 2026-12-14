#include <math.h>
#include "sct013_logic.h"

void sct013_window_add(sct013_window_t *window, double voltage_mv){
    window->count++;
    double delta = voltage_mv - window->mean_mv;
    window->mean_mv += delta / window->count;
    window->squared_deviation += delta * (voltage_mv - window->mean_mv);
}

double sct013_window_current_ma(const sct013_window_t *window, double amps_per_volt){
    if(window->count < 2 || !isfinite(amps_per_volt) || amps_per_volt <= 0){
        return NAN;
    }

    /* mV RMS * A/V equals mA RMS. The window mean removes the DC bias. */
    return sqrt(fmax(0, window->squared_deviation / window->count)) * amps_per_volt;
}

void sct013_state_update(sct013_state_t *state, double current_ma, bool valid, uint32_t operating_ma, uint32_t idle_ma, int64_t now_ms){
    bool was_valid = state->valid;
    state->updated_ms = now_ms;
    state->current_ma = current_ma;
    state->valid = valid && isfinite(current_ma) && current_ma >= 0 && operating_ma > idle_ma;

    if(!state->valid){
        state->active = true;
        state->pending = false;
        return;
    }

    if(!was_valid){
        state->active = current_ma > idle_ma;
        state->pending = false;
        return;
    }

    bool active = state->active;

    if(current_ma >= operating_ma){
        active = true;
    }

    else if(current_ma <= idle_ma){
        active = false;
    }

    if(active == state->active){
        state->pending = false;
        return;
    }

    if(!state->pending){
        state->pending = true;
        state->pending_ms = now_ms;
    }

    if(now_ms - state->pending_ms >= SCT013_SWITCH_DELAY_MS){
        state->active = active;
        state->pending = false;
    }
}
