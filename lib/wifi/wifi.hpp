#ifndef __libwifi_wifi_hpp__
#define __libwifi_wifi_hpp__

#define MAX_WIFI_NETWORKS 4

#define WIFI_NET_1 0
#define WIFI_NET_2 1
#define WIFI_NET_3 2
#define WIFI_NET_4 3

#define USE_NET_1 0x01
#define USE_NET_2 0x02
#define USE_NET_3 0x04
#define USE_NET_4 0x08

#define GET_IF_NET_X_IS_USED(X, N) ((X) & (1 << (N)))

void wifi_init();
const char* wifi_generate_device_id();
bool wifi_config_lock();
void wifi_config_stop_reconnect();

#endif // __libwifi_wifi_hpp__
