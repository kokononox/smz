#ifndef AMS_SHIFT_ROUND_POLICY_H
#define AMS_SHIFT_ROUND_POLICY_H
#include <stdbool.h>
#include <stdint.h>
#include "shift_identity_runtime.h"

/* Standalone decision model; NOT connected to the live controller. The caller
 * must provide the number of wall-minute boundaries crossed since a trusted
 * round-start sample, not a duration rounded down to minutes. Both samples must
 * derive from a trustworthy continuous clock; a reset or clock correction
 * invalidates that assumption. No decision here starts a route or writes flash. */
typedef enum ShiftRoundAction {
    SHIFT_ROUND_UNKNOWN = 0,
    SHIFT_ROUND_CONTINUE,
    SHIFT_ROUND_WAIT_WINDOW,
    SHIFT_ROUND_SWITCH,
    SHIFT_ROUND_REVALIDATE
} ShiftRoundAction;

typedef struct ShiftRoundDecision {
    ShiftRoundAction action;
    ShiftKind target; /* meaningful only for SWITCH */
} ShiftRoundDecision;

ShiftRoundDecision shift_round_decide(bool schedule_enabled, bool clock_trusted,
    ShiftKind origin, uint16_t start_minute, uint32_t boundaries_crossed,
    uint16_t day_start, uint16_t day_end,
    uint16_t night_start, uint16_t night_end);
#endif
