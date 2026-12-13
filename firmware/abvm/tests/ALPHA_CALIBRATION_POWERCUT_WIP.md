# Alpha calibration store: host-only power-cut model

Based on `6569cd7b325e284bc35959c9eace0e2c1bd7e2a7`. Test-only; not a firmware release. The joint build block and host-only recovery gates remain in place. Do not deploy or flash this work.

Run from the repository root:

```
python firmware/abvm/tests/test_alpha_calibration_powercut.py -v
```

The test executes the real `calibration_store.c`, using an in-memory 2 MiB flash model, not actual hardware. It begins with two populated slots and an unrelated legacy light setting, tests both target slots, and simulates reset after each ordered byte step of sector erase (4096 bytes), extension write (256 bytes), and base write (512 bytes), including before the first and after the last step: 4,865 cut positions per target. Following each reset, it checks both updated axes are either the complete old pair or complete new pair, and that unaffected independent and base settings survive. It also checks extension corruption, RAM rollback on verification failure, retry and reload. NOR programming is modeled as bitwise AND. Reported results for each slot: 4,784 old, 81 new; all passed.

As a sensitivity check, a temporary local mutation writing the base before the extension caused the test to fail, as expected. The real source was restored before regressions. Existing storage migration/transaction, alarm USB/manual-start host, interlock wiring, buzzer and Guard+calibration mock integration tests also passed.

Limits: erase/program order and interruption are a deterministic byte-granular model, not RP2040/flash electrical behavior. This is not exhaustive over arbitrary partial bit corruption, nondeterministic erase patterns, flash/controller faults, long-term endurance, or actual power cycles. The recovery integration still mocks persistence, and this test calls storage directly rather than triggering five-second recovery. It does not validate the full firmware, real USB, buzzer, sensors, or board. Repeat tests on hardware and separately test end-to-end recovery persistence and adversarial scenes before considering deployment.
