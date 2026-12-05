// USB serial console for setup. Secrets are typed here and stored in NVS. They are never compiled in.
#include "console_cmds.h"
#include "settings.h"
#include "net.h"
#include "display.h"
#include "k4link.h"
#include "radio.h"
#include "keyer.h"
#include "sidetone.h"
#include "battery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_console.h"
#include "esp_system.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_heap_caps.h"

static int cmd_wifi(int argc, char **argv) {
    if (argc < 2) { printf("usage: wifi \"<ssid>\" [\"<password>\"]\n"); return 1; }
    settings_known_add(argv[1], argc > 2 ? argv[2] : "");
    net_reconnect();
    printf("WiFi saved (ssid '%s'), connecting...\n", g_settings.wifi_ssid);
    return 0;
}

static int cmd_k4(int argc, char **argv) {
    if (argc < 2) {
        printf("usage: k4 <host-or-ip> [port, default 9200] [\"<password>\"]\n"
               "  9200 = plain CAT (recommended, no password)\n  9205 = remote protocol (needs the K4 server password)\n");
        return 1;
    }
    strlcpy(g_settings.k4_host, argv[1], sizeof g_settings.k4_host);
    g_settings.k4_port = argc > 2 ? atoi(argv[2]) : 9200;
    if (argc > 3) strlcpy(g_settings.k4_pass, argv[3], sizeof g_settings.k4_pass);
    settings_save();
    k4link_restart();
    printf("K4 saved: %s:%u (password %zu chars)\n", g_settings.k4_host, g_settings.k4_port, strlen(g_settings.k4_pass));
    return 0;
}

static int cmd_k4port(int argc, char **argv) {
    if (argc < 2) { printf("usage: k4port <port>   9205 = remote protocol (password), 9200 = plain CAT\n"); return 1; }
    g_settings.k4_port = atoi(argv[1]);
    settings_save();
    k4link_restart();
    printf("K4 port %u (%s)\n", g_settings.k4_port, g_settings.k4_port == 9205 ? "remote protocol" : "plain CAT");
    return 0;
}

static int cmd_status(int argc, char **argv) {
    net_status_t n = net_status();
    printf("WiFi : %s '%s' %s RSSI %d dBm  node %s ch %d  (preferred '%s')\n", n.connected ? "CONNECTED" : "not connected",
           n.ssid, n.ip, n.rssi, n.bssid, n.channel, g_settings.wifi_ssid);
    known_net_t k[KNOWN_MAX]; int nk = settings_known_snapshot(k);
    printf("Saved: ");
    for (int i = 0; i < nk; i++) printf("'%s'%s", k[i].ssid, i < nk - 1 ? ", " : "\n");
    if (!nk) printf("(none)\n");
    printf("K4   : %s:%u password %s\n", g_settings.k4_host[0] ? g_settings.k4_host : "(unset)",
           g_settings.k4_port, g_settings.k4_pass[0] ? "(set)" : "(none)");
    printf("LCD  : invert=%u bgr=%u flip=%u backlight=%u%%\n", g_settings.lcd_invert, g_settings.lcd_bgr, g_settings.lcd_flip, g_settings.backlight);
    battery_t bt = battery_get();
    if (bt.present) printf("Batt : %d.%02d V ~%d%%\n", bt.mv / 1000, bt.mv % 1000 / 10, bt.pct);
    else printf("Batt : not detected\n");
    printf("Heap : %lu free, PSRAM %lu free\n", (unsigned long)esp_get_free_heap_size(),
           (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return 0;
}

static int cmd_k4test(int argc, char **argv) {
    if (!g_settings.k4_host[0]) { printf("set the K4 first: k4 <host> [port]\n"); return 1; }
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

static int cmd_k4stat(int argc, char **argv) {
    radio_t r; radio_get(&r);
    unsigned c, a, p, rtt; k4link_stats(&c, &a, &p, &rtt);
    printf("Link : %s (%d)  ping %u ms\n", r.link_text, r.link, rtt);
    printf("Rx   : %u CAT, %u audio, %u pan frames\n", c, a, p);
    printf("VFO  : A %lu  B %lu  mode %s/%s  band %s  split %d sub %d tx %d\n", (unsigned long)r.vfo_a,
           (unsigned long)r.vfo_b, radio_mode_name(r.main.mode), radio_mode_name(r.sub.mode), radio_band_name(r.band),
           r.split, r.sub_on, r.tx);
    printf("Main : AF %d RF -%d BW %d IS %d SMH %d dBm  NB %d NR %d ANF %d\n", r.main.af, r.main.rg, r.main.bw_10hz * 10,
           r.main.is_10hz * 10, r.main.smh_dbm, r.main.nb, r.main.nr, r.main.na);
    printf("Sub  : AF %d RF -%d BW %d SMH %d dBm\n", r.sub.af, r.sub.rg, r.sub.bw_10hz * 10, r.sub.smh_dbm);
    printf("TX   : PC %d%c KS %d CP %d MG %d  TM alc %d cmp %d fwd %d swr %d\n", r.pc, r.pc_range, r.ks, r.cp, r.mg,
           r.tm_alc, r.tm_cmp, r.tm_fwd, r.tm_swr10);
    if (r.err_text[0]) printf("Last error: %s\n", r.err_text);
    return 0;
}

static int cmd_cat(int argc, char **argv) {
    if (argc < 2) { printf("usage: cat <CMD;>   e.g. cat FA;\n"); return 1; }
    printf(k4link_send(argv[1]) ? "sent\n" : "link down\n");
    return 0;
}

static int cmd_trace(int argc, char **argv) {
    bool on = argc > 1 && atoi(argv[1]);
    esp_log_level_set("k4link", on ? ESP_LOG_DEBUG : ESP_LOG_INFO);
    printf("CAT trace %s (S-meter/keepalive lines hidden)\n", on ? "ON" : "OFF");
    return 0;
}

static int cmd_cw(int argc, char **argv) {
    if (argc >= 3) {
        const char *w = argv[1]; int v = atoi(argv[2]);
        if (!strcmp(w, "tx")) { g_settings.cw_tx = v ? 1 : 0; keyer_set_tx(v); }
        else if (!strcmp(w, "tone")) {   // set on the radio; the local value is the fallback
            g_settings.cw_tone = v;
            char b[16]; snprintf(b, sizeof b, "CW%02d;", v / 10); k4link_send(b); k4link_send("CW;");
        }
        else if (!strcmp(w, "vol")) g_settings.cw_vol = v;
        else if (!strcmp(w, "rev") || !strcmp(w, "mode")) {
            if (!strcmp(w, "rev")) g_settings.cw_reverse = v ? 1 : 0;
            else g_settings.cw_mode_b = (argv[2][0] == 'b' || argv[2][0] == 'B');
            radio_t r; radio_get(&r);
            char b[16]; snprintf(b, sizeof b, "KP%c%c%03d;", g_settings.cw_mode_b ? 'B' : 'A',
                                 g_settings.cw_reverse ? 'R' : 'N', r.kp_weight ? r.kp_weight : 100);
            k4link_send(b); k4link_send("KP;");
        }
        else if (!strcmp(w, "kzl")) { char b[16]; snprintf(b, sizeof b, "KZL%04d;", v); k4link_send(b); }
        else { printf("unknown cw setting\n"); return 1; }
        sidetone_set(g_settings.cw_tone, g_settings.cw_vol);
        settings_save();
    }
    unsigned e, d; keyer_stats(&e, &d);
    radio_t r; radio_get(&r);
    printf("CW: keying to K4 %s | vol %u | PTT on btn2/ring %s\n", keyer_tx() ? "ON" : "off", g_settings.cw_vol,
           g_settings.ptt_enable ? "ON" : "off");
    if (r.link == LINK_UP && r.kp_mode)
        printf("    from radio: %d WPM, pitch %d Hz, iambic %c, paddles %s, weight %d\n", r.ks, r.cw_pitch, r.kp_mode,
               r.kp_reverse ? "reversed" : "normal", r.kp_weight);
    else
        printf("    local fallback: pitch %u Hz, iambic %c, paddles %s\n", g_settings.cw_tone,
               g_settings.cw_mode_b ? 'B' : 'A', g_settings.cw_reverse ? "reversed" : "normal");
    printf("    %u KZ elements sent, %u dropped\n", e, d);
    if (argc < 3) printf("usage: cw tx 0|1 | cw tone <Hz> | cw vol <0-100> | cw rev 0|1 | cw mode a|b | cw kzl <ms>\n");
    return 0;
}

static int cmd_ptt(int argc, char **argv) {
    if (argc < 2) { printf("usage: ptt 0|1  (1 = pushbutton 2 / KEY-PTT ring keys the K4; also needs cw tx 1)\n"); return 1; }
    g_settings.ptt_enable = atoi(argv[1]) ? 1 : 0;
    settings_save();
    printf("PTT on button 2 / ring: %s\n", g_settings.ptt_enable ? "ON" : "off");
    return 0;
}

static int cmd_wifiscan(int argc, char **argv) {
    // Same path as Settings > WiFi (pauses reconnect attempts while scanning)
    static net_ap_t aps[24];
    int n = net_scan(aps, 24);
    for (int i = 0; i < n; i++) printf("%-32s %4d dBm%s\n", aps[i].ssid, aps[i].rssi, aps[i].open ? "  open" : "");
    if (!n) printf("no networks found\n");
    return 0;
}

static int cmd_bat(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "scan")) {
        static int tr[200];
        const int gaps[] = {0, 100, 1000, 10000};
        for (int g = 0; g < 4; g++) {
            int mn, mx, mean;
            int n = gaps[g] >= 10000 ? 100 : 400;
            battery_scan(n, gaps[g], &mn, &mx, &mean, tr, 200);
            printf("gap %5d us x%d: pin min %d max %d mean %d (p-p %d mV)\n", gaps[g], n, mn, mx, mean, mx - mn);
            if (g == 2) { printf("  trace:"); for (int i = 0; i < 200; i++) printf(" %d", tr[i]); printf("\n"); }
        }
        return 0;
    }
    battery_t b = battery_get();
    if (b.present) printf("Battery: %d.%03d V  ~%d%%%s\n", b.mv / 1000, b.mv % 1000, b.pct, b.low ? "  LOW" : "");
    else printf("Battery: not detected (switch off or no battery)\n");
    printf("  ADC raw %d, pin %d mV (x2 divider), ripple %d mV (over 16 = no battery, under 10 = connected)\n", b.raw, b.pin_mv, b.ripple_mv);
    printf("  On USB the charger raises the reading; unplug USB for a true resting voltage.\n");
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
        { .command = "k4",     .help = "k4 <host> [port] [\"<password>\"]  set the K4 (default port 9200 plain CAT)", .func = cmd_k4 },
        { .command = "k4port", .help = "k4port <port>  9205 remote protocol, 9200 plain CAT", .func = cmd_k4port },
        { .command = "status", .help = "show WiFi/K4/LCD status", .func = cmd_status },
        { .command = "k4test", .help = "test TCP reachability of the K4 port", .func = cmd_k4test },
        { .command = "lcd",    .help = "lcd <invert 0|1> <bgr 0|1>  fix display colours (reboots)", .func = cmd_lcd },
        { .command = "flip",   .help = "flip <0|1>  rotate display 180 degrees (reboots)", .func = cmd_flip },
        { .command = "bl",     .help = "bl <0-100>  backlight", .func = cmd_bl },
        { .command = "k4stat", .help = "show K4 link and radio state", .func = cmd_k4stat },
        { .command = "cat",    .help = "cat <CMD;>  send a raw CAT command to the K4", .func = cmd_cat },
        { .command = "trace",  .help = "trace <0|1>  print CAT traffic to/from the K4", .func = cmd_trace },
        { .command = "cw",     .help = "cw [tx|tone|vol|rev|mode|kzl] <value>  CW keyer settings", .func = cmd_cw },
        { .command = "ptt",    .help = "ptt 0|1  use pushbutton 2 / jack ring as PTT", .func = cmd_ptt },
        { .command = "wifiscan", .help = "list every 2.4 GHz access point heard", .func = cmd_wifiscan },
        { .command = "bat",    .help = "show battery voltage and estimated charge", .func = cmd_bat },
        { .command = "reboot", .help = "restart", .func = cmd_reboot },
    };
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) esp_console_cmd_register(&cmds[i]);
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
