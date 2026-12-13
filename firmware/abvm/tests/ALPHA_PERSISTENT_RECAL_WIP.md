# Alpha persistent recalibration interlock — WIP, host only

Base: c9012d1492f7f9ed627fbe2bf427fbb15ff52f01. NOT A FIRMWARE BUILD. DO NOT FLASH.

This change connects the existing host-only anchor-rejection interlock to a v3 experimental storage extension. The host interlock now stops the VM before attempting the fault write; on write failure it retains the RAM lock and retries at 5-second intervals. After a successful fault-record commit, restart blocks until validated manual calibration of the affected profile commits. A different profile and failed manual save do not clear it. v2 anchors are read without a fault mask; do not assume this handles legacy migration safely.

Run: `python3 -m unittest firmware.abvm.tests.test_alpha_recal_interlock_lab firmware.abvm.tests.test_alpha_anchor_store_powercut_lab firmware.abvm.tests.test_alpha_wake_interlock_lab -v`. The latter two are pre-existing tests; in particular the power-cut test exercises the v2 store, not the new fault write. All use mocked hardware.

Remaining blockers: A power cut or failure before the fault record commits can leave the prior record without the fault, allowing restart. A failed fault write blocks only in RAM. Failed/corrupt newest records, old extension and downgrade can also restore earlier data. The new v3 fault transaction itself is not power-cut-tested. All entry paths, actual flash timing, USB release, wake, incomplete calibration, joint classifier, recovery and hardware need integration and validation. The experiment performs flash writes after requesting a stop; actual input release, timing and flash wear need review. It remains forbidden to enable lab flags on a device. The full-firmware build gate is untouched.
