#!/usr/bin/env python3
"""Run the real ADC monitor and input routing with simulated voltages/time."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def function(source, marker):
    start = source.index(marker)
    return source[start:source.index("\n}\n", start) + 3]


MOCK = r'''
#ifndef MOCK_H
#define MOCK_H
#include <stdint.h>
#include <stddef.h>
#define MAX_SSID_LEN 32
#define MAX_PASSPHRASE_LEN 64
typedef int gpio_num_t;
typedef void *TaskHandle_t;
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void)(mux))
#define portEXIT_CRITICAL(mux) ((void)(mux))
#define ADC_11db 3
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
uint32_t micros();
uint32_t analogReadMilliVolts(uint8_t);
void delayMicroseconds(uint32_t);
void analogReadResolution(int);
void analogSetPinAttenuation(uint8_t, int);
void vTaskDelay(unsigned);
int xTaskCreate(void (*)(void *), const char *, unsigned, void *, int, TaskHandle_t *);
#endif
'''
PREFIX = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "mock.h"
#include "sct013.cpp"
#include "IOs.h"
IO_t hardware_in[DINPUTS_PIN_COUNT + AINPUTS_PIN_COUNT] = {};
IO_t software_in[DINPUTS_PIN_COUNT + AINPUTS_PIN_COUNT] = {};
static uint64_t now_us;
static double amplitude[2] = {0, 141.421356};
static double bias[2] = {1650, 1650};
static bool fail_task;
uint32_t micros(){ return (uint32_t)now_us; }
int64_t get_tm_ms(){ return now_us / 1000; }
void delayMicroseconds(uint32_t us){ now_us += us; }
void analogReadResolution(int bits){ assert(bits == 12); }
void analogSetPinAttenuation(uint8_t pin, int attenuation){ assert(pin != 4 && attenuation == ADC_11db); }
void vTaskDelay(unsigned ticks){ now_us += ticks * 1000; }
int xTaskCreate(void (*fn)(void *), const char *name, unsigned stack, void *param, int priority, TaskHandle_t *handle){
    if(fail_task) return 0;
    *handle = (void *)1;
    return pdPASS;
}
uint32_t analogReadMilliVolts(uint8_t pin){
    assert(pin == 1 || pin == 7);
    int channel = pin == 1 ? 0 : 1;
    now_us += 40;
    return (uint32_t)lround(bias[channel] + amplitude[channel] * sin(2 * 3.141592653589793 * 60 * now_us / 1000000));
}
typedef struct { int select; bool software_mode; } machine_t;
#define MACHINE_WASHING 0
#define __machine_lock__() true
#define __machine_unlock__() ((void)0)
'''
TEST = r'''
int main(int argc, char **argv){
    current_t washing_threshold = {1000, 100}, dryer_threshold = {1000, 100};
    fail_task = argc > 1;
    machine_t washing = {0, false}, dryer = {1, false};
    assert(!machine_is_free(&washing));
    assert(!sct013_start(NULL, &dryer_threshold));
    assert(sct013_start(&washing_threshold, &dryer_threshold) == !fail_task);
    if(fail_task){ assert(!machine_is_free(&washing)); return 0; }
    assert(machine_is_free(&washing));
    assert(!machine_is_free(&dryer));
    sct013_state_t state = {};
    assert(sct013_get_state(SCT013_DRYER, &state));
    assert(fabs(state.current_ma - 2105) < 10);
    software_in[DRYER_STATE].state = false;
    dryer.software_mode = true;
    assert(machine_is_free(&dryer));
    software_in[DRYER_STATE].state = true;
    assert(!machine_is_free(&dryer));
    dryer.software_mode = false;
    bool active = false;
    hardware_in[NET_BUTTON].state = true;
    assert(IN_is_activated(NET_BUTTON, false));
    assert(!IN_is_activated(NET_BUTTON, true));
    assert(!IN_read_state(-1, true, &active) && !IN_is_activated(100, true));
    bias[0] = 0;
    measure_channel_(0);
    assert(!IN_read_state(WASHING_STATE, false, &active) && active && !machine_is_free(&washing));
    bias[0] = 1650;
    measure_channel_(0);
    assert(machine_is_free(&washing));
    now_us += 2100000;
    assert(!IN_read_state(WASHING_STATE, false, &active) && active && !machine_is_free(&washing));
    puts("PASS: real ADC sampling, mA conversion, input routing, software simulation, invalid bias, stale readings and task failure");
}
'''
ios = (ROOT / "lib/IOs/IOs.c").read_text()
machine = (ROOT / "lib/machine/machine.c").read_text()
with tempfile.TemporaryDirectory(prefix="placals-sct013-integration-") as directory:
    temp = Path(directory)
    (temp / "mock.h").write_text(MOCK)
    for name in ["Arduino.h", "esp_wifi.h", "driver/gpio.h", "freertos/FreeRTOS.h", "freertos/task.h"]:
        target = temp / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text('#include "mock.h"\n')
    (temp / "test.cpp").write_text(PREFIX + function(ios, "bool IN_is_activated(") +
                                  function(ios, "bool IN_read_state(") +
                                  function(machine, "bool machine_is_free(") + TEST)
    command = ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-missing-field-initializers"]
    for path in [temp, ROOT / "lib/sct013", ROOT / "lib/IOs", ROOT / "lib/factory_data", ROOT / "lib/idf_timer"]:
        command += ["-I", str(path)]
    subprocess.run(command + [str(temp / "test.cpp"), str(ROOT / "lib/sct013/sct013_logic.c"),
                              "-o", str(temp / "test")], check=True)
    subprocess.run([str(temp / "test")], check=True)
    subprocess.run([str(temp / "test"), "task-failure"], check=True)
