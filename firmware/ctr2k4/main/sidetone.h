// CW sidetone: a sine tone with shaped edges through the ES8311 codec and the speaker amp.
#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"

bool sidetone_init(i2c_master_bus_handle_t bus);
void sidetone_key(bool down);            // tone on or off (edges are shaped to avoid clicks)
void sidetone_set(int freq_hz, int volume_pct);
