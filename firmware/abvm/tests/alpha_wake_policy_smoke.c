#include <assert.h>
#include <stdio.h>
#include "alpha_wake_policy.h"

static void test_confirmed_arm_suspend_allows_only_mouse_pulse(void) {
    AlphaWakePolicyInput input={
        .alpha_mode=true,
        .sensor_interlock_latched=true,
        .wake_requested=true,
        .arm_host_suspended=true,
        .arm_ready=true,
    };
    AlphaWakePolicyDecision decision;
    assert(alpha_wake_policy_decide(&input,&decision));
    assert(!decision.pico_remote_wakeup);
    assert(decision.arm_mouse_pulse);
}

static void test_confirmed_pico_suspend_allows_remote_wake(void) {
    AlphaWakePolicyInput input={
        .alpha_mode=true,
        .sensor_interlock_latched=true,
        .wake_requested=true,
        .pico_usb_suspended=true,
        .pico_remote_wakeup_enabled=true,
    };
    AlphaWakePolicyDecision decision;
    assert(alpha_wake_policy_decide(&input,&decision));
    assert(decision.pico_remote_wakeup);
    assert(!decision.arm_mouse_pulse);
}

static void test_unknown_awake_or_off_host_is_not_touched(void) {
    AlphaWakePolicyInput input={
        .alpha_mode=true,
        .sensor_interlock_latched=true,
        .wake_requested=true,
        .arm_ready=true,
    };
    AlphaWakePolicyDecision decision;
    assert(!alpha_wake_policy_decide(&input,&decision));
    assert(!decision.pico_remote_wakeup&&!decision.arm_mouse_pulse);

    input.arm_host_suspended=true;
    input.arm_busy=true;
    assert(!alpha_wake_policy_decide(&input,&decision));
    assert(!decision.arm_mouse_pulse);

    input.arm_busy=false;
    input.calibration_active=true;
    assert(!alpha_wake_policy_decide(&input,&decision));
    assert(!decision.arm_mouse_pulse);
}

static void test_no_alpha_interlock_or_request_means_no_wake(void) {
    AlphaWakePolicyInput input={
        .alpha_mode=false,
        .sensor_interlock_latched=true,
        .wake_requested=true,
        .pico_usb_suspended=true,
        .pico_remote_wakeup_enabled=true,
        .arm_host_suspended=true,
        .arm_ready=true,
    };
    AlphaWakePolicyDecision decision;
    assert(!alpha_wake_policy_decide(&input,&decision));
    input.alpha_mode=true;
    input.sensor_interlock_latched=false;
    assert(!alpha_wake_policy_decide(&input,&decision));
    input.sensor_interlock_latched=true;
    input.wake_requested=false;
    assert(!alpha_wake_policy_decide(&input,&decision));
    assert(!decision.pico_remote_wakeup&&!decision.arm_mouse_pulse);
}

int main(void) {
    test_confirmed_arm_suspend_allows_only_mouse_pulse();
    test_confirmed_pico_suspend_allows_remote_wake();
    test_unknown_awake_or_off_host_is_not_touched();
    test_no_alpha_interlock_or_request_means_no_wake();
    puts("PASS: Alpha interlock wake policy allows only confirmed wake transports");
    return 0;
}