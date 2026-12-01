#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"

typedef enum { SRC_KNOB_A, SRC_KNOB_B, SRC_KNOB_C, SRC_KNOB_D, SRC_KNOB_E,
               SRC_BTN1, SRC_BTN2, SRC_BTN3, SRC_BTN4, SRC_COUNT } input_src_t;

typedef enum {
    EV_TURN,        // knob turned. delta = detents (A-D) or raw counts (E)
    EV_PUSH_TURN,   // knob turned while its push switch is held
    EV_SHORT,       // switch released before the long-press threshold, with no turn while held
    EV_LONG,        // switch held past the long-press threshold
} input_ev_type_t;

typedef struct {
    uint8_t type;   // input_ev_type_t
    uint8_t src;    // input_src_t
    int16_t delta;
} input_event_t;

// Key inputs, as bits: true = closed
#define KEYIN_DIT  (1 << 0)
#define KEYIN_DAH  (1 << 1)
#define KEYIN_KEY  (1 << 2)
#define KEYIN_PTT  (1 << 3)   // KEY/PTT ring, which is also pushbutton 2

void inputs_init(i2c_master_bus_handle_t bus);
bool inputs_get_event(input_event_t *ev, uint32_t timeout_ms);
uint8_t inputs_key_state(void);
const char *inputs_src_name(int src);
