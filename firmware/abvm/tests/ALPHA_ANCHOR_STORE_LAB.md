# Original calibration anchors: host-only storage experiment

Base: 59a1f1e296d575e4166a790fc4e72dc4a1769377. DO NOT BUILD OR FLASH. No changes to the existing experimental firmware build gate. `ABVM_ALPHA_ANCHOR_STORE_LAB` requires `ABVM_HOST_ONLY_TEST` and is intentionally not connected to the calibration capture or recovery gate.

Prototype adds an extension v2 containing original centers for both sensors and validity masks, with CRC over the full extension and matching sequence. A test-only manual API atomically writes both centers, tolerances and anchors to the existing A/B store. The ordinary independent update preserves anchors. Data loaded from extension v1 contains no trusted anchors; they are not inferred from current centers. A program binding mismatch also yields no anchor.

Run `python3 firmware/abvm/tests/test_alpha_anchor_store_powercut_lab.py -v`. With simulated flash, tests check 4,865 byte-step cut points per slot, old-or-new manual calibration/anchor pair, bad extension and retry, v1 migration, a recovery-like update, reboot, zero/invalid values, and program binding. Existing base store, joint recovery, alarm and static interlock tests were also run with default flags; none is hardware testing. The manual API is called directly, not through the actual manual calibration flow; this experiment does not persist a fail-safe latch.

## Critical limitations before integration

- Do not mistake a storage prototype for the requested protection. The host-only injected anchor policy still uses RAM; this store is not wired into it. Out-of-limit recovery still leaves the VM running. No durable recalibration-required interlock exists; no start path is blocked for missing anchors.
- The v12 base accepts an entirely erased extension as legacy/absent. Test confirms this yields no trusted anchor, not an automatic stop. A final design must reliably fail closed at all start/recovery paths and must distinguish legacy, corrupted and downgraded states appropriately.
- Older firmware only understands extension v1; it may reject v2 and select an older slot or accept a base without an extension. Rollback/downgrade and re-upgrade can resurrect stale calibration/anchors. A safe compatibility and anti-rollback/migration design is required before deployment; never write this format on a board.
- Corruption tests and byte-step cuts are an abstract flash model. They do not establish RP2040 erase/program/power-loss properties or real firmware timing. Validate full manual capture-to-storage, power cuts, USB/alarm, release, reset and each restart route with hardware before release.
- Optical lookalikes are inherently indistinguishable from the same sensor readings. The ±10 lux anchor does not solve false scene learning.
