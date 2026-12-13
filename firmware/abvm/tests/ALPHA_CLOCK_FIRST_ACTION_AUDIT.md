# Host-only clock request / first-action ordering audit

Base: d8871affba0b62089e2391102d73094658d98e7b. Audit only; no production runtime changes. Do not build or flash the experimental Alpha configuration.

Run `python3 firmware/abvm/tests/test_alpha_clock_first_action_audit.py -v`.

The test extracts the actual `start_control`, `clock_request_allowed`, and `service_clock_request` from `main.c`, and links the experimental Guard. Sensors, clock, VM, keyboard, release, alarm, and host status are mocked. It asserts the relative ordering of clock, light, and VM services in the normal main loop, then emulates that order; it does not run the full main loop.

In one deliberately arranged state, a recognized pair allows manual Guard start; the VM remains stopped, the clock is unsynchronized, a configured clock-request key is due, and the host is mocked as ready. The pair then changes to unknown before the next loop. The real extracted clock service submits one mock key before a simulated VM-only recheck rejects the scene. This is not evidence that a real keyboard report was sent, nor that this state will occur in every startup; it shows the VM-only recheck does not cover this path if these conditions hold.

The negative/sensitivity control adds an artificial earlier gate only in the fixture. It blocks the mock submission for unknown and 251-ms-old samples and invokes mock release/alarm callbacks, while a known sample allows submission. This candidate is NOT an implementation: the fixture controls when the gate is active and omits pending reports, physical release delivery, timing, transitions, actual wake paths, calibration and persistence. An always-on gate could change the agreed one-second in-run behavior. Optical lookalikes remain indistinguishable. The actual firmware build prohibition remains untouched.
