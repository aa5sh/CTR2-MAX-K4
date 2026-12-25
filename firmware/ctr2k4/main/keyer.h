// On-device CW: iambic keyer (A/B) and straight key, local sidetone, keying the K4 via KZ, PTT.
#pragma once
#include <stdbool.h>

void keyer_init(void);
void keyer_set_tx(bool on);      // send keying to the K4. Starts from the saved setting (on by default).
bool keyer_tx(void);
void keyer_stats(unsigned *elements, unsigned *dropped);
