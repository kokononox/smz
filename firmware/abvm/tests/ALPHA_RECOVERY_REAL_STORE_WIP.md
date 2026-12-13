# Joint Alpha recovery + real store: host-only integration

Based on `68ceef95382210f9a382c887dbad5861c5350bd4`. This is an experiment, not a release; do not flash or deploy. All experiment flags and the global build block remain unchanged.

Run:

```
python firmware/abvm/tests/test_alpha_joint_recovery_real_store.py -v
python firmware/abvm/tests/test_alpha_calibration_powercut.py -v
```

The new harness links the real `guard_runtime.c` (joint host experiment), `calibration_runtime.c` (host-only recovery experiment), and `calibration_store.c`. It uses simulated sensors, VM, time and 2 MiB flash. The original integration harness is reused for mocks and fixtures; the Python runner renames its entry point in a temporary copy. Different compile flags intentionally link the host objects: never use these flags to build device firmware.

Tested: full nine-position calibration, a 4.5-lux drift first on each axis, five-second capture, no flash update while Guard runs, stopping Guard then deferred write and reinitialization from flash; flash verification failure, preserved RAM center, 5-second retry delay, successful retry and reload; ten selected byte-step interruption points during the actual deferred write; reboot with no prior save; midpoint ambiguity for pairs (10,20) and (10,15), one-second fail-closed stop; known-scene interruption resetting recovery; and no learning for simultaneous drift on both axes. Earlier standalone store test models 4,865 interruption positions on each sector but does not traverse the recovery service.

The new center is not durable while Guard is running: if power is lost after the RAM center changes and before the deferred write succeeds, the last committed center is loaded on reboot. This is existing behavior, not a new fix; the functional and safety tradeoff requires review. An unrelated scene producing the same pair of light readings is indistinguishable from the active scene and may be learned; these tests do not prove scene identity or prevent cumulative drift.

The flash model uses ordered, byte-granular interruptions and bitwise-AND writes. Ten sampled cuts in this end-to-end harness do not prove all physical failure modes. The device main loop, real flash, USB/HID, buzzer, sensor timing and physical restart are not covered. Build-block verification, previous storage migration, alarm host and interlock wiring tests passed. Full regression, electrical power-cut tests, real sensor data and board validation are still required.
