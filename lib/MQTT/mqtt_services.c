#include <string.h>
#include <inttypes.h>
#include <math.h>

#include "esp_wifi.h"
#include "mqtt_services.h"
#include "mqtt.h"
#include "dosing.h"

#include "machine.h"
#include "mcp23017.h"
#include "clock.h"
#include "IOs.h"
#include "macros/macros.h"

#define mqtt_services_priv_lib__ static inline

#define __mqtt_services_lock__(service)                                           \
    (!service.private_.os_src.semph ||                                             \
     xSemaphoreTake(service.private_.os_src.semph, pdMS_TO_TICKS(5000)) == pdTRUE)

#define __mqtt_services_unlock__(service)                 \
    do {                                                  \
        if(service.private_.os_src.semph){                 \
            xSemaphoreGive(service.private_.os_src.semph); \
        }                                                 \
    } while(0)

char report_buf[4096] = { 0 };
mqtt_monitor_t mqtt_monitor = { 0 };

mqtt_services_priv_lib__ void monitor_init();
mqtt_services_priv_lib__ void monitor_task(void *params);

void mqtt_services_init(){
    monitor_init();
}

void mqtt_monitor_request_status_update(){
    printf("vai obter mutex\n\n");
    __mqtt_services_lock__(mqtt_monitor);
    printf("obteve mutex\n\n");
    mqtt_monitor.private_.report.requested = 1;
    __mqtt_services_unlock__(mqtt_monitor);
}

mqtt_services_priv_lib__ void monitor_init(){
    mqtt_monitor.private_.os_src.semph = xSemaphoreCreateMutex();
    xTaskCreate(monitor_task, "monitor", 8192, NULL, 1, NULL);
}

mqtt_services_priv_lib__ bool monitor_get_report_request(){
    __mqtt_services_lock__(mqtt_monitor);
    bool req = mqtt_monitor.private_.report.requested ? true : false;
    __mqtt_services_unlock__(mqtt_monitor);

    return req;
}

mqtt_services_priv_lib__ void monitor_reset_request(){
    __mqtt_services_lock__(mqtt_monitor);
    mqtt_monitor.private_.report.requested = 0;
    __mqtt_services_unlock__(mqtt_monitor);
}

mqtt_services_priv_lib__ const char* machine_state_to_str(machine_select_t select){
    static char wstate[sizeof("error")] = "";
    static char dstate[sizeof("error")] = "";

    machine_t *machine = select == MACHINE_WASHING ? &washing : &dryer;
    char *mstate = select == MACHINE_WASHING ? wstate : dstate;

    const char *states[] = { "free", "busy", "error" };
    int st = machine->history.state;

    memcpy(mstate, states[st], strlen(states[st]) + 1);
    return mstate;
}

mqtt_services_priv_lib__ void get_wifi_ap_info(wifi_ap_record_t *ap_info, char *pswd){
    if(esp_wifi_sta_get_ap_info(ap_info) != ESP_OK){
        __rstmem__(ap_info->ssid, sizeof(ap_info->ssid));

        ap_info->ssid[0] = '-';
        ap_info->rssi = 0;
        pswd[0] = '-';

        return;
    }

    wifi_config_t conf = { 0 };

    if(esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK){
        __atrstr__(pswd, =, (char*)conf.sta.password);
        return;
    }

    pswd[0] = '-';
    pswd[1] = '\0';
}

mqtt_services_priv_lib__ bool get_dosing_report(char *buf, size_t buf_sz){
    dosing_state_t dosing = { 0 };

    if(!dosing_get_state(&dosing)){
        memset(dosing.mac, 0xFF, sizeof(dosing.mac));
    }

    char report_buf[768] = "null";

    if(dosing.report_valid){
        const dosing_report_t *report = &dosing.report;
        char current[32] = "null";

        if(isfinite(report->io.input.i)){
            snprintf(current, sizeof(current), "%.9g", (double)report->io.input.i);
        }

        int len = snprintf(
            report_buf, sizeof(report_buf),
            "{'s_mac':'%02X:%02X:%02X:%02X:%02X:%02X',"
            "'io':{'input':{'i':%s,'opx':[%u,%u,%u,%u],'alert_n':%u},"
            "'output':{'pumps':[%u,%u,%u,%u],'pumps_cut':%u,'fail_rst':%u,'valve':%u}},"
            "'status':%d,'mode':%d}",
            report->s_mac[0], report->s_mac[1], report->s_mac[2],
            report->s_mac[3], report->s_mac[4], report->s_mac[5],
            current,
            report->io.input.opx[0], report->io.input.opx[1], report->io.input.opx[2], report->io.input.opx[3],
            report->io.input.alert_n,
            report->io.output.pumps[0], report->io.output.pumps[1], report->io.output.pumps[2], report->io.output.pumps[3],
            report->io.output.pumps_cut, report->io.output.fail_rst, report->io.output.valve,
            report->status, report->mode
        );

        if(len < 0 || (size_t)len >= sizeof(report_buf)){
            return false;
        }
    }

    int len = snprintf(
        buf, buf_sz,
        "{'mac':'%02X:%02X:%02X:%02X:%02X:%02X','paired':%s,'online':%s,"
        "'report-valid':%s,'last-report-ms':%" PRId64 ",'report':%s}",
        dosing.mac[0], dosing.mac[1], dosing.mac[2], dosing.mac[3], dosing.mac[4], dosing.mac[5],
        dosing.paired ? "true" : "false", dosing.online ? "true" : "false",
        dosing.report_valid ? "true" : "false", dosing.last_report_ms, report_buf
    );

    return len >= 0 && (size_t)len < buf_sz;
}

mqtt_services_priv_lib__ bool monitor_publish_report(){
    __mqtt_services_lock__(mqtt_monitor);
    memset(report_buf, 0, sizeof(report_buf));

    char pswd[MAX_PASSPHRASE_LEN + 1] = __empty_mem__;
    wifi_ap_record_t ap_info = __empty_mem__;

    get_wifi_ap_info(&ap_info, pswd);

    char dosing_buf[1024] = { 0 };

    if(!get_dosing_report(dosing_buf, sizeof(dosing_buf))){
        __mqtt_services_unlock__(mqtt_monitor);
        return false;
    }

    int len = snprintf(
        report_buf, sizeof(report_buf),

        "{                                      \n"
        "   'event-timestamp': %ld,             \n"
        "   'firmware-version': '%s',           \n"
        "   'firmware-updating': %d,            \n"
        "                                       \n"
        "   'washing': {                        \n"
        "       'status': '%s',                 \n"
        "       'error': %d,                    \n"
        "       'stage': %d,                    \n"
        "       'locked': %d,                   \n"
        "       'start-timestamp': %ld          \n"
        "   },                                  \n"
        "                                       \n"
        "   'dryer': {                          \n"
        "       'status': '%s',                 \n"
        "       'error': %d,                    \n"
        "       'stage': %d,                    \n"
        "       'locked': %d,                   \n"
        "       'start-timestamp': %ld          \n"
        "   },                                  \n"
        "                                       \n"
        "   'peripherals': {                    \n"
        "       'mcp': '%s',                    \n"
        "       'rtc': '%s',                    \n"
        "       'dosing': %s                    \n"
        "   },                                  \n"
        "                                       \n"
        "   'io': {                             \n"
        "       'inputs': {                     \n"
        "           'washing-state': %d,        \n"
        "           'dryer-state': %d,          \n"
        "           'stage-1': %d,              \n"
        "           'stage-2': %d,              \n"
        "           'stage-3': %d,              \n"
        "           'stage-4': %d,              \n"
        "           'dongle-washing': %d,       \n"
        "           'dongle-dryer': %d          \n"
        "       }                               \n"
        "   },                                  \n"
        "                                       \n"
        "   'pumps': {                          \n"
        "       'P1': %d,                       \n"
        "       'P2': %d,                       \n"
        "       'P3': %d,                       \n"
        "       'P4': %d,                       \n"
        "       'P5': %d,                       \n"
        "       'P6': %d,                       \n"
        "       'P7': %d                        \n"
        "   },                                  \n"
        "                                       \n"
        "   'wifi': {                           \n"
        "       'ssid': '%s',                   \n"
        "       'pswd': '%s',                   \n"
        "       'rssi': %d                      \n"
        "   }                                   \n"
        "}                                        ",

        (long)clock_now(),
        "0.0.1",
        0,

        machine_state_to_str(MACHINE_WASHING),
        washing.err,
        washing.history.stage_num,
        washing.history.locked,
        (long)washing.history.start_oper_tm,

        machine_state_to_str(MACHINE_DRYER),
        dryer.err,
        dryer.history.stage_num,
        dryer.history.locked,
        (long)dryer.history.start_oper_tm,

        "online",
        "online",
        dosing_buf,

        IN_is_activated(WASHING_STATE, washing.software_mode),
        IN_is_activated(DRYER_STATE, dryer.software_mode),
        IN_is_activated(STAGE_1, washing.software_mode),
        IN_is_activated(STAGE_2, washing.software_mode),
        IN_is_activated(STAGE_3, washing.software_mode),
        IN_is_activated(STAGE_4, washing.software_mode),
        IN_is_activated(DONGLE_WAS, washing.software_mode),
        IN_is_activated(DONGLE_DRY, dryer.software_mode),

        mcp_read_gpiox_state(&mcp, MCP_GPIO_NUM_0x0),
        mcp_read_gpiox_state(&mcp, MCP_GPIO_NUM_0x1),
        mcp_read_gpiox_state(&mcp, MCP_GPIO_NUM_0x2),
        mcp_read_gpiox_state(&mcp, MCP_GPIO_NUM_0x3),
        mcp_read_gpiox_state(&mcp, MCP_GPIO_NUM_0x4),
        mcp_read_gpiox_state(&mcp, MCP_GPIO_NUM_0x5),
        mcp_read_gpiox_state(&mcp, MCP_GPIO_NUM_0x6),

        ap_info.ssid,
        pswd,
        ap_info.rssi
    );

    if(len < 0 || (size_t)len >= sizeof(report_buf)){
        __mqtt_services_unlock__(mqtt_monitor);
        return false;
    }

    mqtt_publish(report_buf, MQTT_STATUS_TOPIC);
    __mqtt_services_unlock__(mqtt_monitor);

    return true;
}

mqtt_services_priv_lib__ void monitor_task(void *params){
    __loop__ {
        __delay__(100);

        if(!monitor_get_report_request() || !mqtt_is_connected()){
            continue;
        }

        monitor_publish_report();
        monitor_reset_request();
    }
}
