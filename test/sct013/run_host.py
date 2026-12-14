#!/usr/bin/env python3
"""Exercise RMS conversion, hysteresis, debounce and invalid measurements."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
TEST = r'''
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "sct013_logic.h"

int main(void){
    sct013_window_t window = {0};
    for(int i = 0; i < 1000; i++){
        /* 100 mV RMS, 60 Hz, 1.65 V DC bias, 5 kHz sample rate. */
        sct013_window_add(&window, 1650.0 + 141.421356 * sin(2.0 * 3.141592653589793 * 60 * i / 5000));
    }
    assert(fabs(sct013_window_current_ma(&window, 20.0) - 2000.0) < 0.1);
    window = (sct013_window_t){0};
    for(int i = 0; i < 1000; i++) sct013_window_add(&window, 1500);
    assert(sct013_window_current_ma(&window, 20.0) == 0);
    assert(isnan(sct013_window_current_ma(&window, 0)));

    sct013_state_t state = {0};
    sct013_state_update(&state, 50, true, 1000, 100, 10);
    assert(state.valid && !state.active);
    sct013_state_update(&state, 1200, true, 1000, 100, 100);
    assert(!state.active);
    sct013_state_update(&state, 1200, true, 1000, 100, 1100);
    assert(state.active);
    sct013_state_update(&state, 500, true, 1000, 100, 1500);
    assert(state.active);
    sct013_state_update(&state, 50, true, 1000, 100, 1600);
    sct013_state_update(&state, 500, true, 1000, 100, 2000);
    sct013_state_update(&state, 50, true, 1000, 100, 2100);
    assert(state.active);
    sct013_state_update(&state, 50, true, 1000, 100, 3100);
    assert(!state.active);
    sct013_state_update(&state, 0, false, 1000, 100, 3200);
    assert(!state.valid && state.active);
    sct013_state_update(&state, NAN, true, 1000, 100, 3300);
    assert(!state.valid && state.active);
    sct013_state_update(&state, 50, true, 100, 100, 3400);
    assert(!state.valid && state.active);
    state = (sct013_state_t){0};
    sct013_state_update(&state, 500, true, 1000, 100, 3500);
    assert(state.active); /* Unknown initial dead band is occupied. */
    puts("PASS: RMS in mA, DC removal, hysteresis, debounce, invalid input and conservative startup");
}
'''
with tempfile.TemporaryDirectory(prefix="placals-sct013-") as directory:
    temp = Path(directory)
    (temp / "test.c").write_text(TEST)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-I", str(ROOT / "lib/sct013"), str(temp / "test.c"),
                    str(ROOT / "lib/sct013/sct013_logic.c"), "-lm", "-o", str(temp / "test")], check=True)
    subprocess.run([str(temp / "test")], check=True)
