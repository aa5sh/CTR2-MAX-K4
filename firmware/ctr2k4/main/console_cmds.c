// USB serial console for setup. Secrets are typed here and stored in NVS. They are never compiled in.
#include "console_cmds.h"
#include "settings.h"
#include "net.h"
#include "display.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_console.h"
#include "esp_system.h"
#include "esp_heap_caps.h"

static int cmd_wifi(int argc, char **argv) {
    if (argc < 2) { printf("usage: wifi \"<ssid>\" [\"<password>\"]\n"); return 1; }
    strlcpy(g_settings.wifi_ssid, argv[1], sizeof g_settings.wifi_ssid);
    strlcpy(g_settings.wifi_pass, argc > 2 ? argv[2] : "", sizeof g_settings.wifi_pass);
    settings_save();
    net_reconnect();
    printf("WiFi saved (ssid '%s'), connecting...\n", g_settings.wifi_ssid);
    return 0;
}

static int cmd_k4(int argc, char **argv) {
    if (argc < 3) { printf("usage: k4 <host-or-ip> \"<k4-remote-password>\" [port, default 9205]\n"); return 1; }
    strlcpy(g_settings.k4_host, argv[1], sizeof g_settings.k4_host);
    strlcpy(g_settings.k4_pass, argv[2], sizeof g_settings.k4_pass);
    g_settings.k4_port = argc > 3 ? atoi(argv[3]) : 9205;
    settings_save();
    printf("K4 saved: %s:%u (password %zu chars)\n", g_settings.k4_host, g_settings.k4_port, strlen(g_settings.k4_pass));
    return 0;
}

static int cmd_status(int argc, char **argv) {
    net_status_t n = net_status();
    printf("WiFi : ssid '%s' pass %s  -> %s %s RSSI %d dBm\n", g_settings.wifi_ssid,
           g_settings.wifi_pass[0] ? "(set)" : "(none)", n.connected ? "CONNECTED" : "not connected", n.ip, n.rssi);
    printf("K4   : %s:%u password %s\n", g_settings.k4_host[0] ? g_settings.k4_host : "(unset)",
           g_settings.k4_port, g_settings.k4_pass[0] ? "(set)" : "(none)");
    printf("LCD  : invert=%u bgr=%u flip=%u backlight=%u%%\n", g_settings.lcd_invert, g_settings.lcd_bgr, g_settings.lcd_flip, g_settings.backlight);
    printf("Heap : %lu free, PSRAM %lu free\n", (unsigned long)esp_get_free_heap_size(),
           (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return 0;
}

static int cmd_k4test(int argc, char **argv) {
    if (!g_settings.k4_host[0]) { printf("set the K4 first: k4 <host> <password>\n"); return 1; }
    if (!net_status().connected) { printf("WiFi not connected\n"); return 1; }
    printf("TCP connect to %s:%u ... ", g_settings.k4_host, g_settings.k4_port); fflush(stdout);
    int e = net_tcp_probe(g_settings.k4_host, g_settings.k4_port, 3000);
    printf(e ? "FAILED (errno %d)\n" : "OK - the K4 is listening\n", e);
    return e ? 1 : 0;
}

static int cmd_lcd(int argc, char **argv) {
    if (argc < 3) { printf("usage: lcd <invert 0|1> <bgr 0|1>   (reboots to apply)\n"); return 1; }
    g_settings.lcd_invert = atoi(argv[1]) ? 1 : 0;
    g_settings.lcd_bgr = atoi(argv[2]) ? 1 : 0;
    settings_save();
    esp_restart();
    return 0;
}

static int cmd_bl(int argc, char **argv) {
    if (argc < 2) { printf("usage: bl <0-100>\n"); return 1; }
    g_settings.backlight = atoi(argv[1]);
    display_set_backlight(g_settings.backlight);
    settings_save();
    return 0;
}

static int cmd_flip(int argc, char **argv) {
    if (argc < 2) { printf("usage: flip <0|1>  (1 = rotate 180 degrees, reboots)\n"); return 1; }
    g_settings.lcd_flip = atoi(argv[1]) ? 1 : 0;
    settings_save();
    esp_restart();
    return 0;
}

static int cmd_reboot(int argc, char **argv) { esp_restart(); return 0; }

void console_start(void) {
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t rc = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    rc.prompt = "ctr2k4>";
    esp_console_dev_usb_serial_jtag_config_t uc = ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&uc, &rc, &repl));
    esp_console_register_help_command();
    const esp_console_cmd_t cmds[] = {
        { .command = "wifi",   .help = "wifi \"<ssid>\" [\"<password>\"]  set WiFi and connect", .func = cmd_wifi },
        { .command = "k4",     .help = "k4 <host> \"<password>\" [port]  set K4 remote server (default port 9205)", .func = cmd_k4 },
        { .command = "status", .help = "show WiFi/K4/LCD status", .func = cmd_status },
        { .command = "k4test", .help = "test TCP reachability of the K4 port", .func = cmd_k4test },
        { .command = "lcd",    .help = "lcd <invert 0|1> <bgr 0|1>  fix display colours (reboots)", .func = cmd_lcd },
        { .command = "flip",   .help = "flip <0|1>  rotate display 180 degrees (reboots)", .func = cmd_flip },
        { .command = "bl",     .help = "bl <0-100>  backlight", .func = cmd_bl },
        { .command = "reboot", .help = "restart", .func = cmd_reboot },
    };
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) esp_console_cmd_register(&cmds[i]);
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
