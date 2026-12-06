#ifndef AMS_SHIFT_MODE_RUNTIME_H
#define AMS_SHIFT_MODE_RUNTIME_H

#include <stdbool.h>
#include <stdint.h>
#include "shift_identity_runtime.h"

/* The maintained switch is active-low: closed to ground means night. */
#define SHIFT_MODE_DEBOUNCE_MS 50u

typedef struct ShiftModeRuntime {
    bool initialized;
    bool stable;
    bool candidate_night;
    bool selected_night;
    uint32_t candidate_since;
} ShiftModeRuntime;

void shift_mode_runtime_reset(ShiftModeRuntime *state);
/* Returns true when a new debounced day/night value becomes available. */
bool shift_mode_runtime_sample(ShiftModeRuntime *state, bool switch_closed,
                               uint32_t now);
/* UNKNOWN is returned while the input is starting or changing. */
ShiftKind shift_mode_runtime_current(const ShiftModeRuntime *state);
bool shift_mode_runtime_matches(const ShiftModeRuntime *state,
                                ShiftKind expected);

#endif
