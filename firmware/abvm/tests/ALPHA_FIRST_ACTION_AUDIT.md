# Host-only audit: first action after start

Base: bdb79271393c4bdef22890939c1248cc7914ec67. Audit only; the runtime and firmware build prohibition are unchanged. Do not build or flash.

Run `python3 firmware/abvm/tests/test_alpha_first_action_audit.py -v`.

The test extracts `start_control` and the prefix of `service_vm` from main.c and links the actual experimental Guard. The sensor values, VM status/tick and actuator sink are mocked. A recognized snapshot permits a manual start. The sensor pair is then changed to an unknown value before the simulated first VM action. With the VM set to running, the actual Guard service starts its one-second uncertainty timer without stopping the VM. The extracted service_vm prefix reaches a mocked action sink once. At 1002 ms the Guard stops the mock VM. This demonstrates a dispatch opportunity in this particular host setup, not a physical movement, an actual HID report, or an end-to-end test.

A separate intentionally artificial always-closed test gate prevents the mocked sink from being reached. This controls sensitivity of the test; it is not an implementation proposal or evidence of a safe fix. The initial start test, manual profile update and direct-command check are inherited from alpha_boot_start_audit.c; direct commands need not imply any program installed on the target computer.

Real actuator queues, pre-existing queued actions, complete main-loop ordering, transitional scenes, manual calibration, false matches and real hardware remain unverified. A solution must respect the specified no-motion-before-recognition behavior while preserving safe input releases and must not assume all nine positions need recalibration. In particular, test redesigns against startup/wake behavior before changing runtime. The one-second interlock remains unchanged by this audit.
