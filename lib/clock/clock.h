#ifndef __libclock_clock_h__
#define __libclock_clock_h__

#include <stdint.h>
#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

bool clock_init(void);
bool clock_is_on(void);

void clock_sync(time_t timestamp);

uint32_t clock_now(void);

#ifdef __cplusplus
}
#endif

#endif