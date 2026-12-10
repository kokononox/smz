#ifndef AMS_CALIBRATION_BANK_INSTALL_H
#define AMS_CALIBRATION_BANK_INSTALL_H
#include <stdbool.h>
#include "shift_identity_runtime.h"
/* Caller must serialize all store writes, selector changes and Guard users.
 * A successful install alone is not authorization to start a macro. */
bool calibration_bank_install_selected(ShiftKind requested);
#endif
