#include <Arduino.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "get_time.h"
#include "sct013.h"

#define SCT013_WINDOW_MS 200
#define SCT013_SAMPLE_INTERVAL_US 200
#define SCT013_MIN_SAMPLES 200
#define __sct013_priv_lib__ static inline

static const uint8_t sensor_gpio[SCT013_CHANNEL_COUNT] = {
    SCT013_WASHING_GPIO, SCT013_DRYER_GPIO
};

static const double sensor_gain[SCT013_CHANNEL_COUNT] = {
    SCT013_WASHING_AMPS_PER_VOLT, SCT013_DRYER_AMPS_PER_VOLT
};

static current_t thresholds[SCT013_CHANNEL_COUNT] = {};
static sct013_state_t states[SCT013_CHANNEL_COUNT] = {};
static portMUX_TYPE state_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t read_task = NULL;

__sct013_priv_lib__ void measure_channel_(int channel){
    sct013_window_t window = {};
    bool valid = true;
    uint32_t start = micros();

    while((uint32_t)(micros() - start) < SCT013_WINDOW_MS * 1000U){
        uint32_t voltage_mv = analogReadMilliVolts(sensor_gpio[channel]);

        /* Reject clipping and missing bias; never interpret these as idle. */
        if(voltage_mv <= 150 || voltage_mv >= 3100){
            valid = false;
        }

        sct013_window_add(&window, voltage_mv);
        delayMicroseconds(SCT013_SAMPLE_INTERVAL_US);
    }

    valid = valid && window.count >= SCT013_MIN_SAMPLES && window.mean_mv >= 1000 && window.mean_mv <= 2300;

    double current_ma = sct013_window_current_ma(&window, sensor_gain[channel]);
    int64_t now = get_tm_ms();

    portENTER_CRITICAL(&state_mux);
    sct013_state_update(&states[channel], current_ma, valid, thresholds[channel].operating, thresholds[channel].idle, now);
    portEXIT_CRITICAL(&state_mux);
}

static void sct013_read_task_(void *params){
    for(;;){
        for(int i = 0; i < SCT013_CHANNEL_COUNT; i++){
            measure_channel_(i);
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

bool sct013_start(const current_t *washing, const current_t *dryer){
    if(read_task){
        return true;
    }

    if(!washing || !dryer){
        return false;
    }

    thresholds[SCT013_WASHING] = *washing;
    thresholds[SCT013_DRYER] = *dryer;
    analogReadResolution(12);

    for(int i = 0; i < SCT013_CHANNEL_COUNT; i++){
        analogSetPinAttenuation(sensor_gpio[i], ADC_11db);
        /* Prime both channels before machine_setup() checks saved history. */
        measure_channel_(i);
    }

    return xTaskCreate(sct013_read_task_, "SCT013-Read", 4096, NULL, 1, &read_task) == pdPASS;
}

bool sct013_get_state(sct013_channel_t channel, sct013_state_t *state){
    if(!state || channel < SCT013_WASHING || channel >= SCT013_CHANNEL_COUNT){
        return false;
    }

    portENTER_CRITICAL(&state_mux);
    *state = states[channel];
    portEXIT_CRITICAL(&state_mux);

    if(!read_task || get_tm_ms() - state->updated_ms > SCT013_STALE_MS){
        state->valid = false;
        state->active = true;
    }

    return state->valid;
}
