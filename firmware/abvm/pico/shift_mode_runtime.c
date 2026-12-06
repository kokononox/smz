#include "shift_mode_runtime.h"

#include <string.h>

void shift_mode_runtime_reset(ShiftModeRuntime *state) {
    if (state) memset(state, 0, sizeof(*state));
}

bool shift_mode_runtime_sample(ShiftModeRuntime *state, bool switch_closed,
                               uint32_t now) {
    if (!state) return false;
    if (!state->initialized) {
        state->initialized = true;
        state->candidate_night = switch_closed;
        state->candidate_since = now;
        return false;
    }
    if (switch_closed != state->candidate_night) {
        state->candidate_night = switch_closed;
        state->candidate_since = now;
        return false;
    }
    if ((!state->stable || state->selected_night != state->candidate_night) &&
        (uint32_t)(now - state->candidate_since) >= SHIFT_MODE_DEBOUNCE_MS) {
        state->stable = true;
        state->selected_night = state->candidate_night;
        return true;
    }
    return false;
}

ShiftKind shift_mode_runtime_current(const ShiftModeRuntime *state) {
    if (!state || !state->initialized || !state->stable ||
        state->candidate_night != state->selected_night)
        return SHIFT_GLOBAL;
    return state->selected_night ? SHIFT_NIGHT : SHIFT_DAY;
}

bool shift_mode_runtime_matches(const ShiftModeRuntime *state,
                                ShiftKind expected) {
    return (expected == SHIFT_DAY || expected == SHIFT_NIGHT) &&
           shift_mode_runtime_current(state) == expected;
}
