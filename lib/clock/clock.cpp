#include <time.h>
#include <sys/time.h>

#include <RTClib.h>

#include "clock.h"
#include "macros/macros.h"

static RTC_DS3231 rtc;
static bool rtc_on = false;

extern "C" bool clock_init(void){
    uint32_t start = millis();

    /*
     * POSIX TZ syntax:
     *
     * UTC+3 == UTC-3
     */
    setenv("TZ", "UTC+3", 1);
    tzset();

    while(millis() - start <= 10000){
        printf("Trying init RTC...\n");

        if(rtc.begin()){
            rtc_on = true;
            return true;
        }

        __delay__(500);
    }

    return false;
}

extern "C" bool clock_is_on(void){
    return rtc_on;
}

extern "C" void clock_sync(time_t timestamp){
    struct timeval tv = {
        .tv_sec = timestamp,
        .tv_usec = 0
    };

    /*
     * Unix timestamp is always UTC.
     */
    settimeofday(&tv, NULL);

    /*
     * Keep RTC synchronized with the same Unix timestamp.
     */
    if(rtc_on){
        rtc.adjust(DateTime(timestamp));
    }

    struct tm local;

    localtime_r(&timestamp, &local);

    printf(
        "%04d-%02d-%02d %02d:%02d:%02d\n",
        local.tm_year + 1900,
        local.tm_mon + 1,
        local.tm_mday,
        local.tm_hour,
        local.tm_min,
        local.tm_sec
    );
}

extern "C" uint32_t clock_now(void){
    return (uint32_t)time(NULL);
}
