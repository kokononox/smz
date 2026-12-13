# Alpha original-anchor policy: incomplete host-only experiment

Base: 9e51cc1e54187bb41b4acbe0bb93082560cb27f8. DO NOT BUILD OR FLASH. The existing experimental firmware build gate remains in place. This does not implement the requested final safety behavior.

With `ABVM_ALPHA_ANCHOR_POLICY_LAB=1` and `ABVM_HOST_ONLY_TEST=1`, the real calibration recovery path rejects an updated center over 100 tenths of lux from a manually injected test anchor. Unknown anchors reject all changes. The test uses the actual host Guard, calibration service and store, with mocked sensor, VM and flash. Run `python3 firmware/abvm/tests/test_alpha_anchor_policy_integration_lab.py -v`.

The test starts at 10 lux, injects 10 as the original, accepts 14.5 and 19, and rejects 23.5. The 19-lux center saves/reloads after Guard is stopped. Crucially, on rejecting 23.5 the test confirms VM remains running: the required fail-safe stop is NOT implemented.

The injected anchor lives in RAM and is cleared at init. It is NOT the persisted manual calibration, and must never be inferred from a recovered center. Before any deployment: design versioned storage and safe migration (old records have no trusted anchor); atomically persist manual calibration and anchors; test save failure and power cuts; trip the full interlock with release, alarm and a persistent/reboot-safe block on all restart paths until manual calibration; verify both axes, boundary conditions, and actual hardware. The existing manual-start path clears the current sensor latch and is not sufficient. Two light readings cannot distinguish physically different scenes with identical readings; anchoring does not fix scene misidentification. Experimental flags are host-only.
