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
    int pin_mv;        // calibrated voltage at the GPIO pin
} battery_t;

void battery_init(void);
void battery_tick(void);          // call from the main loop; samples about twice a second
battery_t battery_get(void);
