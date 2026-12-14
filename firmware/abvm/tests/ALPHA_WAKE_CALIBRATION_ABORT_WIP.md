# Interlocked wake during calibration — WIP, do not flash

Based on d9209c5453866f65e40f465e98baab47bca0a5db plus the supplied alpha-wake-guard-v4-WIP patch and host fixtures. While the Alpha sensor interlock is latched, an in-progress wake is discarded locally if calibration becomes active. A retry is delayed and a waiting recovery phase is cleared. This prevents the local wake state machine from resuming a stale pulse/resume/settle/dismiss state after calibration ends.

The host test exercises the extracted real wake code with mocked I/O in each of those four phases, checks local state and absence of new mock submissions, and runs a negative control with the new branch disabled. Run `python3 -m unittest discover -s firmware/abvm/tests -p 'test_alpha*.py' -v`. The new branch does not retract, cancel, or prove delivery of any already queued/sent I/O. There is no hardware test, target build, USB or UART end-to-end test.

This does NOT implement Enter while the sensor interlock is latched, automatic start after wake, or a complete calibration/wake interaction. The power-cut and active-profile transition gap also remains open. The experimental joint firmware build prohibition is unchanged. This branch and CI are work in progress; do not flash or deploy.
