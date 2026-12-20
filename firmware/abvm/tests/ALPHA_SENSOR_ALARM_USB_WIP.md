# Sensor alarm across USB cleanup — experimental

Based on `0e2c34f0a4014403f8e8b4ccbd0b8200187de4dd`. This is not a release; do not flash or deploy. The separate joint Alpha build block and host-only recovery gates remain untouched.

USB suspend/unmount and actor release previously called unconditional `buzzer_silence()`, which clears the repeating sensor alarm even while the interlock latch remains set. They now use `buzzer_silence_except_sensor_alarm()`: ordinary audio is still silenced, but an active sensor interlock alarm keeps playing. Explicit `buzzer_silence()` and `buzzer_sensor_alarm_stop()` remain unchanged. A sensor interlock is now a soft stop: it releases actors, sounds the repeating alarm, and inhibits automation, but does not persist a recalibration lock. The physical manual Start remains available (legacy recalibration flags are advisory); Start or Stop acknowledges the alarm. Guard classification/watchdog decisions are suspended during the cycle's restart/USB-return/Startup phases while raw light sampling remains active for desktop-ready detection.

Run from repository root:

```
python firmware/abvm/tests/test_alpha_sensor_alarm_usb_host.py -v
python firmware/abvm/tests/test_alpha_interlock_wiring.py -v
python firmware/abvm/tests/test_abvm_buzzer.py -v
```

The new host test compiles the actual `buzzer.c` and extracts `release_all_actors`, `start_control`, and the three USB callbacks verbatim from `main.c`. PWM, Guard, VM, keyboard, mouse, cycle, storage and sensor functions are mocks; it exercises no actual USB stack, physical start button, flash, sensors or hardware. It checks suspend/resume, unmount, a pending buzzer action, repeated alarm, lower-priority cue, ordinary/watchdog audio cleanup, manual-start failures and success. The regression test fails on the unmodified baseline and passes on this branch. It does not test the full main loop, every call path, or safety during hardware faults. It cannot validate the actual sound or input release on a device.

Remaining: full firmware/toolchain and main-loop integration testing, real USB/HID release and manual start on hardware, real flash persistence and fault/power-cut tests, adversarial optical scenes and sensor validation. The 1-second interlock and 5-second recovery behavior are not altered here.
