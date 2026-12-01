// Assignable controls: every knob action and button maps to a radio function.
// The map is saved in NVS. Function IDs are stored by value, so only append to ctrl_fn_t.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "inputs.h"
#include "radio.h"

typedef enum {
    FN_NONE,
    // turn functions
    FN_VFO_A, FN_AF_MAIN, FN_AF_SUB, FN_RF_MAIN, FN_RF_SUB, FN_POWER, FN_KEYER_SPEED,
    FN_BW_MAIN, FN_BW_SUB, FN_SHIFT_MAIN, FN_MIC_GAIN, FN_COMP,
    // switch functions
    FN_BAND_UP, FN_BAND_DN, FN_MODE_NEXT, FN_MODE_PREV, FN_SPLIT, FN_SUB_RX, FN_AF_MUTE,
    FN_NB, FN_NR, FN_ANF, FN_STEP, FN_RIT_CLEAR,
    // added in stage 3 (append only)
    FN_VFO_B, FN_RIT_OFFSET, FN_NR_LEVEL, FN_VFO_A_FAST,          // turn
    FN_CW_TX, FN_SETTINGS, FN_MODE_MENU, FN_BAND_MENU, FN_RIT, FN_XIT, // switch
    FN_COUNT
} ctrl_fn_t;

typedef struct { uint8_t turn, push_turn, press, hold; } knob_map_t;
typedef struct { uint8_t press, hold; } button_map_t;

// Assignment slots: 5 knobs x 4 actions, then 4 buttons x 2 actions
#define CTRL_SLOTS (5 * 4 + 4 * 2)
typedef struct { const char *name; bool turn; } ctrl_slot_info_t;

void controls_init(void);                       // loads the saved map
void controls_handle(const input_event_t *ev);
void controls_tick(void);                       // call every ~10 ms; paces tuning commands
void controls_knob_text(int k, const radio_t *r, char *name, size_t nn, char *val, size_t vn);
void controls_fn_value(int fn, const radio_t *r, char *val, size_t vn);   // value text for a turn function
uint32_t controls_vfo_a(const radio_t *r);
int controls_step_hz(void);
const char *controls_fn_label(int fn);
const knob_map_t *controls_knob_map(int k);
const button_map_t *controls_button_map(int b);
int controls_fn_for_event(const input_event_t *ev);

// Settings UI access
ctrl_slot_info_t controls_slot_info(int slot);
int controls_slot_get(int slot);
void controls_slot_set(int slot, int fn);       // saves
void controls_reset_defaults(void);             // saves
// List of the functions valid for a turn or a switch slot, in display order
int controls_fn_list(bool turn, const uint8_t **list);
