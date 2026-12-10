#include "shift_round_policy.h"

ShiftRoundDecision shift_round_decide(bool enabled, bool trusted, ShiftKind origin,
    uint16_t start, uint32_t crossed, uint16_t ds, uint16_t de,
    uint16_t ns, uint16_t ne) {
    ShiftRoundDecision result = {SHIFT_ROUND_UNKNOWN, SHIFT_GLOBAL};
    if (!enabled || !trusted || (origin != SHIFT_DAY && origin != SHIFT_NIGHT) ||
        start >= 1440u || !shift_schedule_valid(ds, de, ns, ne) ||
        shift_kind_at_minute(start, ds, de, ns, ne) != origin) return result;
    /* Count the minute boundaries until the origin window ends, including
     * the boundary at the exclusive end. This also detects re-entry after a
     * full day without scanning or overflowing on long elapsed intervals. */
    uint16_t end = origin == SHIFT_DAY ? de : ne;
    uint32_t until_end = (uint32_t)((end + 1440u - start) % 1440u);
    bool left = crossed >= until_end;
    uint16_t current = (uint16_t)((start + crossed % 1440u) % 1440u);
    ShiftKind active = shift_kind_at_minute(current, ds, de, ns, ne);
    if (!left) result.action = SHIFT_ROUND_CONTINUE;
    else if (active == SHIFT_GLOBAL) result.action = SHIFT_ROUND_WAIT_WINDOW;
    else if (active != origin) { result.action = SHIFT_ROUND_SWITCH; result.target = active; }
    else result.action = SHIFT_ROUND_REVALIDATE; /* re-entry is not continuity */
    return result;
}
