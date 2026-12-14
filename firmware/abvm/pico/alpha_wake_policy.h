#ifndef AMS_ABVM_ALPHA_WAKE_POLICY_H
#define AMS_ABVM_ALPHA_WAKE_POLICY_H

#include <stdbool.h>

typedef struct AlphaWakePolicyInput {
    bool alpha_mode;
    bool sensor_interlock_latched;
    bool wake_requested;
    bool calibration_active;
    bool pico_usb_suspended;
    bool pico_remote_wakeup_enabled;
    bool arm_host_suspended;
    bool arm_ready;
    bool arm_busy;
} AlphaWakePolicyInput;

typedef struct AlphaWakePolicyDecision {
    bool pico_remote_wakeup;
    bool arm_mouse_pulse;
} AlphaWakePolicyDecision;

/* While the Alpha sensor interlock is latched, the only permitted host-facing
 * outputs are the two explicit wake transports, and only for a confirmed
 * suspended host.  This function never authorizes keyboard, power-button,
 * mirror, macro, or calibration output. */
bool alpha_wake_policy_decide(const AlphaWakePolicyInput *input,
                              AlphaWakePolicyDecision *decision);

#endif