# Host-only recalibration interlock experiment — unsafe and incomplete

Base commit: c50c36c418fe299a5edf42573938d6b59aaba30f. DO NOT BUILD OR FLASH. The experimental joint firmware-build prohibition remains in place; this added switch is host-only and deliberately rejected without ABVM_HOST_ONLY_TEST.

When the persisted-anchor lab rejects an attempted recovery (outside its original-anchor limit or missing anchor), the experiment queues a fault. During the next Guard service call it stops the mocked VM and emits the existing sensor-interlock event. Guard start and start-after-restart reject while an in-RAM profile bit is set. A matching profile's bit is cleared only after validated manual capture, successful host-lab store and successful Guard state update. Failed writes and successful recalibration of another profile do not clear the bit. This is an intentionally partial experiment, NOT a complete safety interlock.

Run `python3 firmware/abvm/tests/test_alpha_recal_interlock_lab.py -v`. Real Guard, experimental calibration/store run with a mocked VM, sensors, buttons and flash; tests exercise both axes, missing anchor on recovery, a failed store followed by a successful manual capture, the two Guard start APIs, and loss of the latch on reboot. Separate pre-existing tests for USB/alarm extract main functions with mocks and DO NOT establish that this new fault causes real HID/USB release, alarm delivery or complete main-loop behavior.

Critical unresolved blockers:
- The recalibration-required bits are volatile. A reboot clears them. A write only after fault detection would have a power-loss race; durable storage alone is insufficient without an explicitly fail-closed strategy covering interruption before and during persistence. The fixture reproduces this failure.
- Missing original anchors do not prevent initial start; they are detected only if a recovery is attempted. Existing partial-calibration behavior, all direct/automatic/cycle/wake start paths, and main's separate manual-start latch must be reconciled and end-to-end tested.
- The event queue, release of real inputs, alarms, failed writes, reboots during faults or calibration, asynchronous/interrupt timing, corruption, migration/rollback, and physical power-cut properties require full integration and hardware tests. No independent-sensor experiment is authorized for firmware builds.
- Identical sensor readings cannot reliably distinguish optical lookalikes; the anchor limit does not solve the wrong-scene issue.
