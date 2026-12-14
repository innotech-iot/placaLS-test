#ifndef SCT013_LOGIC_H
#define SCT013_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define SCT013_SWITCH_DELAY_MS 1000

typedef struct {
    uint32_t count;
    double mean_mv;
    double squared_deviation;
} sct013_window_t;

typedef struct {
    double current_ma;
    int64_t updated_ms;
    int64_t pending_ms;
    bool valid;
    bool active;
    bool pending;
} sct013_state_t;

#ifdef __cplusplus
extern "C" {
#endif

void sct013_window_add(sct013_window_t *window, double voltage_mv);
double sct013_window_current_ma(const sct013_window_t *window, double amps_per_volt);
void sct013_state_update(sct013_state_t *state, double current_ma, bool valid, uint32_t operating_ma, uint32_t idle_ma, int64_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
