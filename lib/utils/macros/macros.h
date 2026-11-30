#ifndef __libutils_macros_h__
#define __libutils_macros_h__

#include <string.h>

#define __atrstr__(d, _, s) memcpy(d, s, strlen(s) + 1)
#define __rstmem__(m, s)    memset(m, 0, s)
#define __empty_mem__      { 0 }

#define __loop__      for(;;)
#define __delay__(ms) vTaskDelay(pdMS_TO_TICKS(ms))

#endif // __libutils_macros_h__
