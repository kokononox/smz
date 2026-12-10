#ifndef AMS_SHIFT_HANDOFF_H
#define AMS_SHIFT_HANDOFF_H
#include <stdbool.h>
#include "shift_round_policy.h"
/* Host-testable handoff protocol, not connected to the live controller. The
 * owner must persist/recover its handoff marker before issuing a switch, stop
 * Guard and actors before installing a bank, and supply trusted observations.
 * Reset or any ambiguous outcome must NOT replay a command automatically. */
typedef enum ShiftHandoffPhase {
    HANDOFF_IDLE, HANDOFF_WAIT_WINDOW, HANDOFF_SWITCH_PENDING,
    HANDOFF_WAIT_BRIDGE, HANDOFF_WAIT_RELEASE, HANDOFF_WAIT_PRESS,
    HANDOFF_RECHECK, HANDOFF_INSTALL, HANDOFF_READY, HANDOFF_BLOCKED
} ShiftHandoffPhase;
typedef struct ShiftHandoff {
    ShiftHandoffPhase phase;
    ShiftKind origin, target;
} ShiftHandoff;
/* Called only after the full round timer has elapsed and its actors are stopped.
 * CONTINUE ends the handoff; UNKNOWN/REVALIDATE block instead of guessing. */
void shift_handoff_begin(ShiftHandoff *h, ShiftKind origin, ShiftRoundDecision d);
/* WAIT_WINDOW takes no action in a gap. A SWITCH decision latches exactly one
 * target; owner must durably record the handoff before running that route. */
bool shift_handoff_window(ShiftHandoff *h, ShiftRoundDecision d);
/* Call only after route has completed and a real USB disconnect/reconnect or
 * independently verified reboot occurred. Failure/ambiguity must block. */
bool shift_handoff_switched(ShiftHandoff *h, bool reboot_verified);
/* Bridge verification includes a fresh trusted clock and target identity. */
bool shift_handoff_bridge(ShiftHandoff *h, bool verified, ShiftKind current_window,
                          ShiftKind identity);
/* An actual released sample followed by a new press is required. */
void shift_handoff_button(ShiftHandoff *h, bool pressed, ShiftKind current_window,
                          ShiftKind physical);
/* Repeat bridge/clock/selector verification after the press; do not authorize
 * install based on an earlier sample. */
bool shift_handoff_recheck(ShiftHandoff *h, bool verified, ShiftKind current_window,
                           ShiftKind identity, ShiftKind physical);
/* Called after a fully serialized, checked Guard bank install. */
bool shift_handoff_installed(ShiftHandoff *h, bool ok, ShiftKind current_window,
                             ShiftKind identity, ShiftKind physical, ShiftKind bank);
void shift_handoff_block(ShiftHandoff *h);
#endif
