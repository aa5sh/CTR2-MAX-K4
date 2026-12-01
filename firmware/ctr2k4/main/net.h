#pragma once
#include <stdbool.h>

typedef struct { bool connected; char ip[16]; int rssi; int channel; char bssid[18]; char ssid[33]; } net_status_t;
void net_init(void);                 // start WiFi STA using g_settings (no-op if no SSID)
void net_reconnect(void);            // apply new SSID/password
net_status_t net_status(void);
typedef struct { char ssid[33]; int rssi; bool open; } net_ap_t;
int net_scan(net_ap_t *out, int max);   // blocking (about 2 s). Call from a worker task, not the UI
// Open a TCP connection to host:port and close it. Returns 0 on success, or an errno.
int net_tcp_probe(const char *host, int port, int timeout_ms);
