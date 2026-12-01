// K4 remote-server client: connection, login, keepalive and command sending.
#pragma once
#include <stdbool.h>

void k4link_start(void);
// Queue a CAT command, such as "FA00014074000;". Returns false if the link is down or the queue is full.
bool k4link_send(const char *cmd);
// Ask the link to reconnect, for example after the settings change
void k4link_restart(void);
// Diagnostic counters
void k4link_stats(unsigned *rx_cat, unsigned *rx_audio, unsigned *rx_pan, unsigned *rtt_ms);
