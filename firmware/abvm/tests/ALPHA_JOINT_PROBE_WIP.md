# Alpha joint Guard experiment — not firmware ready

Based on `wip/alpha-smart-neighbor-tolerance` commit `5702b639545bd677b93e3c8e7e72b2d6f6c1bbbe`. Default builds still use the old independent classifier and interlock. No hardware deployment or release is authorized by this experiment.

`guard_runtime_alpha_joint_probe()` reads Guard calibration state and returns 0 for incomplete calibration or uncertain pairs. Its preliminary assumptions: +/-10 lux per axis from the latest centers, L-infinity distance and calibration tolerances interpreted as error bounds. These require design and hardware validation; unknown scenes can imitate known signatures.

For host-only Guard experiments, `-DABVM_ALPHA_JOINT_EXPERIMENT=1` routes fully calibrated Alpha Guard classification and interlock through the joint probe. A no-result pair is fail-closed; it does not inherit the old widened one-axis hysteresis. Partial calibration retains the old behavior. The flag defaults to 0. To avoid shipping an unsafe hybrid with the existing independent five-second recovery, `calibration_runtime.c` deliberately prevents a full Alpha build if the experiment flag is globally enabled. Do not selectively enable the flag for Guard in a firmware build.

Host tests from repository root:

```
gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=1 -Ifirmware/abvm/include -Ifirmware/abvm/pico firmware/abvm/pico/guard_runtime.c firmware/abvm/tests/abvm_dual_guard_alpha_runtime_smoke.c -o /tmp/alpha-base && /tmp/alpha-base
gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=1 -Ifirmware/abvm/include -Ifirmware/abvm/pico firmware/abvm/pico/guard_runtime.c firmware/abvm/tests/alpha_joint_guard_probe_smoke.c -o /tmp/alpha-probe && /tmp/alpha-probe
gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=1 -DABVM_ALPHA_JOINT_EXPERIMENT=1 -Ifirmware/abvm/include -Ifirmware/abvm/pico firmware/abvm/pico/guard_runtime.c firmware/abvm/tests/alpha_joint_guard_active_smoke.c -o /tmp/alpha-active && /tmp/alpha-active
gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=1 -Ifirmware/abvm/include -Ifirmware/abvm/pico -Ifirmware/abvm/tests firmware/abvm/pico/calibration_runtime.c firmware/abvm/tests/alpha_calibration_runtime_smoke.c -o /tmp/alpha-cal && /tmp/alpha-cal
```

Not yet integrated or tested end-to-end: joint-compatible five-second recovery and persistence, stale sample and transaction faults across the whole stack, alarm and manual restart, full software regression, device builds and board tests. With the present 1-second unknown interlock and five-second independent recovery, merely turning on the joint classifier is not a working solution. A wider joint recognition region can also prevent independent recovery from triggering. Preserve all safety gates when reconciling these paths.

## Joint-compatible recovery: host-only exploration

`alpha_joint_recovery_lab.c` is an isolated candidate, not compiled or used by firmware. It tests one possible policy: while a complete calibration and a unique joint decision still identify the active scene, allow a five-second window for one drifting axis if the other stays within its raw calibration noise and uniquely identifies the same scene independently. The drifting axis must exceed its stored noise and must not uniquely identify a different scene. The existing sample window helper is used through a lab adapter only. The 1-second unknown interlock is unchanged; unknown or stale evidence resets the proposed window. When both axes drift beyond their noise, no learning occurs. This conservative idea may reject real drift or learn from an unknown scene that happens to mimic a known one; unique optical readings do not prove identity. It needs real capture data, threat review and full integration tests before any firmware use.

`alpha_calibration_runtime_smoke.c` now characterizes a 4.5-lux drift (with 2-lux raw noise) that stays independently recognizable and therefore produces no recovery under the current firmware. This confirms the trigger gap; it is not a firmware fix.

```
gcc -std=c11 -Wall -Wextra -Werror -Ifirmware/abvm/pico firmware/abvm/tests/alpha_joint_recovery_lab.c -o /tmp/alpha-joint-recovery-lab && /tmp/alpha-joint-recovery-lab
```

No interlock relaxation, production integration, persistence logic, alarm wiring, or device firmware build was added. Do not install the prototype.

## Host-only Guard + calibration integration

`ABVM_ALPHA_JOINT_RECOVERY_LAB=1` adds an experimental branch to the actual calibration service; it is inactive by default and requires `ABVM_HOST_ONLY_TEST=1`. The original global joint firmware build block is unchanged, even with the host test flag. Never selectively compile flags into a device firmware: the separate object flags below are exclusively a test harness. The real Guard and calibration modules execute together, with mocked sensor, VM and nonvolatile-storage functions. This is not a complete main-loop, real flash, real alarm, or device test.

The current host-only follow-up also permits recovery with incomplete calibration, provided both axes of the active profile are calibrated and the unaffected axis uniquely identifies it. The worn axis may have no unique match, but cannot point at a different profile. The recovery exception is bounded to five seconds; otherwise Guard stops. Candidates remain in RAM until Guard is stopped and the VM/HID outputs appear idle; a failed deferred write holds a RAM restart lock. The host-only start preflight requires both axes to uniquely agree and remain within their stored tolerances. A plausible unknown scene can imitate a known optical signature, and a power cut can discard a volatile candidate; neither risk is resolved by mocked tests. The full firmware build gate remains unchanged, and no claim is made that these tests make the policy safe to deploy.

Run the host integration test from the repository root:

```
C='gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=1 -Ifirmware/abvm/include -Ifirmware/abvm/pico -Ifirmware/abvm/tests'
$C -DABVM_ALPHA_JOINT_EXPERIMENT=1 -c firmware/abvm/pico/guard_runtime.c -o /tmp/alpha-int-guard.o
$C -DABVM_ALPHA_JOINT_RECOVERY_LAB=1 -DABVM_HOST_ONLY_TEST=1 -c firmware/abvm/pico/calibration_runtime.c -o /tmp/alpha-int-cal.o
$C -c firmware/abvm/tests/alpha_joint_recovery_integration_smoke.c -o /tmp/alpha-int-test.o
$C /tmp/alpha-int-guard.o /tmp/alpha-int-cal.o /tmp/alpha-int-test.o -o /tmp/alpha-int-test
/tmp/alpha-int-test
```

Host cases include both directions, no early center update, stale and changed-scene interruptions, partial-calibration recovery on either sensor, simultaneous drift, unknown scene interlock, deferred persistence, failed save and retry, and reload from mocked storage. The stop event is verified; physical buzzer, input release and restart wiring are not covered. Still required: real main-loop and storage integration, adversarial scene tests, alarm/manual restart behavior, full regression, embedded toolchain build, and board validation.

UBSan executable startup failed in this environment because `libubsan.so.1` is unavailable; the ordinary host tests passed without it.
