#ifndef __libconfig_portal_config_portal_h__
#define __libconfig_portal_config_portal_h__

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t config_portal_init(void);
void config_portal_open(void);
bool config_portal_is_active(void);

#ifdef __cplusplus
}
#endif

#endif
