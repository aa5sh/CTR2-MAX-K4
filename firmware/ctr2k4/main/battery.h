#pragma once
#include <stdbool.h>
#include <stdint.h>

// Internal 1S LiPo, sensed on the display board's GPIO9 through a resistor divider.
// There is no fuel gauge and no charge-status line, so this is a voltage-based estimate.
typedef struct {
    bool present;      // false when the battery switch is off or no battery is fitted
    int mv;            // battery voltage, filtered
    int pct;           // 0-100 estimate from the LiPo discharge curve
    bool low;          // below the low-battery threshold
    int raw;           // last raw ADC reading (for diagnostics)
    int pin_mv;        // calibrated voltage at the GPIO pin (window median)
    int ripple_mv;     // spread of the last window at the pin; high = charger with no battery
    bool valid;        // at least one window measured
} battery_t;

void battery_init(void);          // starts a low-priority sampling task (one 40 ms window every 0.5 s)
battery_t battery_get(void);
// Diagnostic: n single raw reads spaced us_gap apart; fills min/max/mean in pin mV
void battery_scan(int n, int us_gap, int *min_mv, int *max_mv, int *mean_mv, int *trace, int trace_n);
