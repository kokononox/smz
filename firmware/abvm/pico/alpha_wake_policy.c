#include "alpha_wake_policy.h"

bool alpha_wake_policy_decide(const AlphaWakePolicyInput *input,
                              AlphaWakePolicyDecision *decision) {
    if (!decision) return false;
    decision->pico_remote_wakeup = false;
    decision->arm_mouse_pulse = false;
    if (!input || !input->alpha_mode ||
        !input->sensor_interlock_latched ||
        !input->wake_requested || input->calibration_active)
        return false;

    decision->pico_remote_wakeup =
        input->pico_usb_suspended && input->pico_remote_wakeup_enabled;
    decision->arm_mouse_pulse =
        input->arm_host_suspended && input->arm_ready && !input->arm_busy;
    return decision->pico_remote_wakeup || decision->arm_mouse_pulse;
}