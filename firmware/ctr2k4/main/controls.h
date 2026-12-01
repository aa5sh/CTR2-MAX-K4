// Assignable controls: every knob and button maps to a radio function.
// The assignment table is data-driven, so a later stage can make it user-editable and save it in NVS.
#pragma once
#include <stdint.h>
#include "inputs.h"
#include "radio.h"

typedef enum {
    FN_NONE,
    // knob (turn) functions
    FN_VFO_A, FN_AF_MAIN, FN_AF_SUB, FN_RF_MAIN, FN_RF_SUB, FN_POWER, FN_KEYER_SPEED,
    FN_BW_MAIN, FN_BW_SUB, FN_SHIFT_MAIN, FN_MIC_GAIN, FN_COMP,
    // switch functions
    FN_BAND_UP, FN_BAND_DN, FN_MODE_NEXT, FN_MODE_PREV, FN_SPLIT, FN_SUB_RX, FN_AF_MUTE,
    FN_NB, FN_NR, FN_ANF, FN_STEP, FN_RIT_CLEAR,
    FN_COUNT
} ctrl_fn_t;

typedef struct { uint8_t turn, push_turn, press, hold; } knob_map_t;
typedef struct { uint8_t press, hold; } button_map_t;

void controls_init(void);
void controls_handle(const input_event_t *ev);
void controls_tick(void);   // call every ~10 ms. Paces the tuning commands
// Text for knob panel k (0-3 = A-D): function label and current value
void controls_knob_text(int k, const radio_t *r, char *name, size_t nn, char *val, size_t vn);
// The VFO A frequency to display. While turning this is the local target, not the radio's lagging echo.
uint32_t controls_vfo_a(const radio_t *r);
int controls_step_hz(void);
const char *controls_fn_label(int fn);
const knob_map_t *controls_knob_map(int k);
const button_map_t *controls_button_map(int b);
