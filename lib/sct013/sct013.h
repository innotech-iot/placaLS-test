#ifndef SCT013_H
#define SCT013_H

#include <stdbool.h>
#include "factory_conf.h"
#include "sct013_logic.h"

/* Temporary washing ADC pin: GPIO4 remains assigned to the network button. */
#define SCT013_WASHING_GPIO 1
#define SCT013_DRYER_GPIO   7

/* Starting values from the reference project; verify each physical channel. */
#ifndef SCT013_WASHING_AMPS_PER_VOLT
#define SCT013_WASHING_AMPS_PER_VOLT 21.05
#endif
#ifndef SCT013_DRYER_AMPS_PER_VOLT
#define SCT013_DRYER_AMPS_PER_VOLT 21.05
#endif

#define SCT013_STALE_MS 2000

typedef enum {
    SCT013_WASHING,
    SCT013_DRYER,
    SCT013_CHANNEL_COUNT
} sct013_channel_t;

#ifdef __cplusplus
extern "C" {
#endif

/* Start after factory_file_load(), before machine history recovery. */
bool sct013_start(const current_t *washing, const current_t *dryer);
bool sct013_get_state(sct013_channel_t channel, sct013_state_t *state);

#ifdef __cplusplus
}
#endif
#endif
