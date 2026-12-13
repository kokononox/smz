# Persisted original anchors: host-only runtime integration

Base: f56122379b77a8c79819ce4d3054f4f14517201b. DO NOT BUILD OR FLASH. The existing firmware build gate remains enabled. The integration is compiled only with ABVM_HOST_ONLY_TEST, ABVM_ALPHA_ANCHOR_STORE_LAB, ABVM_ALPHA_ANCHOR_POLICY_LAB and ABVM_ALPHA_PERSISTED_ANCHOR_LAB. The experimental joint recovery mode is also used by this test. No production enablement is implied.

Validated Alpha manual calibration is routed to the experimental transactional center/anchor store. The recovery gate reads each axis's original anchor from storage instead of an injected RAM anchor. A missing anchor rejects that axis's center update. Other logic remains as before. The persist-storage lab document describes critical legacy, erased-extension and downgrade/rollback limitations.

Run `python3 firmware/abvm/tests/test_alpha_anchor_persisted_integration_lab.py -v`. This tests real Guard, calibration runtime and store code with mocked sensor data, flash and VM actions. A generated test fixture simulates manual button events and supplies paired readings, not real buttons or sensors. For each sensor, manual calibration, reboot, recovery +4.5 and +9 lux, rejection at +13.5, deferred storage and reboot are covered. Missing anchor and a failed manual flash write are checked; a failed replacement retains both prior anchors and centers and retry succeeds. The original byte-step store test, earlier policy test, USB alarm host test and static interlock wiring tests also pass. These tests do not model real flash or hardware.

## Known blockers

- An over-limit or missing-anchor recovery is rejected but does NOT stop the running VM; the test explicitly confirms this. A missing anchor does NOT block start (the test fixture starts without one). A persistent, reboot-safe recalibration-required latch, full interlock (release/stop/alarm), and guards for every start path are absent. The earlier USB-alarm test exercises a different existing interlock, not this missing linkage.
- Write failure during calibration does not grant a new anchor, but must be covered with every real interlock and restart path. Some manual/runtime operations are tested with stubs. The 9,730 cut points are for the store API from the preceding test, not cuts across this whole manual/recovery integration.
- v1 migration/downgrade safety and handling of entirely erased extension remain unresolved. Optical lookalikes remain indistinguishable with identical two-sensor readings.
- No complete firmware build, on-board testing, real USB testing, or real power-cut testing has been performed. Never use this experiment on a board.
