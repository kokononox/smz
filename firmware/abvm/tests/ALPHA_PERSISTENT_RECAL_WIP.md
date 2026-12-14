# Alpha persistent recalibration interlock — WIP, host only

Base: c9012d1492f7f9ed627fbe2bf427fbb15ff52f01. NOT A FIRMWARE BUILD. DO NOT FLASH.

This change connects the existing host-only anchor-rejection interlock to a v3 experimental storage extension. The host interlock now stops the VM before attempting the fault write; on write failure it retains the RAM lock and retries at 5-second intervals. After a successful fault-record commit, restart blocks until validated manual calibration of the affected profile commits. A different profile and failed manual save do not clear it. v2 anchors are read without a fault mask; do not assume this handles legacy migration safely.

Run: `python3 -m unittest firmware.abvm.tests.test_alpha_recal_interlock_lab firmware.abvm.tests.test_alpha_anchor_store_powercut_lab firmware.abvm.tests.test_alpha_wake_interlock_lab -v`. The latter two are pre-existing tests; in particular the power-cut test exercises the v2 store, not the new fault write. All use mocked hardware.

Remaining blockers: A power cut or failure before the fault record commits can leave the prior record without the fault, allowing restart. A failed fault write blocks only in RAM. Failed/corrupt newest records, old extension and downgrade can also restore earlier data. The new v3 fault transaction itself is not power-cut-tested. All entry paths, actual flash timing, USB release, wake, incomplete calibration, joint classifier, recovery and hardware need integration and validation. The experiment performs flash writes after requesting a stop; actual input release, timing and flash wear need review. It remains forbidden to enable lab flags on a device. The full-firmware build gate is untouched.

## Write readback check (host-only follow-up)

`persist()` now rejects a reported successful write when the just-written extension bytes differ from the intended page. A mocked dropped-extension write reproduces the old false success and is rejected with this change; a retry is exercised. The guard is compiled only in the persistent recalibration host lab. Four relevant host test modules passed, including wake and pre-existing v2 power-cut tests.

This is NOT a power-cut solution: record validation still accepts an absent erased extension for legacy compatibility, including on a later reboot, and falls back to an older valid slot on corruption. No durable guard is yet written before recovery, no atomic recovery-and-clear transaction exists, and the v3 fault transaction has not been validated against real flash cuts. Do not enable lab flags or flash. Recovery and the joint classifier remain unintegrated in production firmware. Actual flash wear, timing, boot migration, concurrent cores, physical input release and power-loss behavior remain unverified.

## Recovery transaction prototype (host only)

Version 4 adds per-axis in-progress masks. Experimental `alpha_anchor_recovery_begin` persists a marker; `alpha_anchor_recovery_commit` commits a within-anchor center and clears the corresponding marker together. A still-pending marker blocks Guard start after reboot; matching manual calibration also clears it. The commit API checks the manual anchor bound but its caller must still validate the joint classification, sensor freshness, stable samples and ambiguity. A synthetic v3 record with a fault was read and migrated; this is not a comprehensive migration or downgrade test.

At this earlier prototype stage the five-second recovery runtime did not call these APIs; see the host-only connection below. Do not use on hardware. Flash operations are synchronous and not yet integrated safely with a running VM, input release, interrupts, wake, or multicore behavior. Do not write a marker while the VM is running without addressing those issues. Ten sampled byte-step cuts during commit produced old+pending or new+clear in the host mock, not a physical power-loss guarantee. The marker write before sampling, cuts during that write, erased-extension legacy fallback, corrupted-newest fallback, repeated writes/wear, migration/downgrade, and actual hardware still require design or validation. Pending currently blocks startup until manual calibration or an explicit commit; no automatic reboot-resume policy has been implemented. Never enable lab flags or flash this branch.


## Connected recovery runtime: deferred transaction (host-only)

The current experimental runtime no longer writes a recovery marker before sampling. It holds a five-second stable candidate in RAM, validates the unchanged manual anchor bound (±100 tenths of lux), and updates the live Guard center. Flash is not written while Guard is active. After Guard has stopped and the VM, keyboard and mouse output paths report idle, one axis center is committed transactionally; a failed save holds a RAM start lock and retries after five seconds. A reset before a successful save discards only the volatile candidate and leaves the prior stored center intact. The start-preflight lab requires a fresh pair whose two axes uniquely identify the same profile and both remain within their stored tolerances.

The recovery collector no longer requires all nine profiles to be calibrated: both axes for the active profile must be calibrated; the unaffected axis must uniquely identify that profile, and neither axis may conflict with another profile. Host integration covers recovery on either axis with only profile 1 calibrated, interrupted samples, bounded/unmarked saves, retry, and power-cut outcomes in the storage mock.

This is still a host-only experiment. Mocked `hid_keyboard_busy`/mouse-idle signals and flash do not prove main-loop timing or physical release. The existing full-firmware build gate remains; do not enable lab flags in a device build or flash this branch. Real board, physical power-cut, USB/HID quiescence, watchdog/alarm, wear and complete adversarial-scene tests remain mandatory. The optical healthy-axis rule is not proof of scene identity.

## Partial-calibration interlock follow-up (host-only)

Outside recovery, the experimental joint classifier requires both axes to independently and uniquely agree; a one-axis-only match cannot suppress the uncertainty stop. During a single bounded five-second recovery window, only for the active profile and a fresh pair, the unaffected axis may serve as the unique profile signal while the other axis has no conflicting unique match. If recovery does not complete by the window deadline, Guard stops. The independent start preflight is stricter: both axes must uniquely agree and each value must be inside its saved tolerance. Host tests cover these cases; this does not enable production joint classification or certify real scenes. Firmware build gate remains. NOT A BUILD. DO NOT FLASH.
