# Alpha wake / calibration continuation — HOST TEST ONLY

Base: `69feb33da62e3b06aa4564ee0bbbc7c66fa46362`. Not a release or flashable firmware. The existing experimental build gates remain in place.

The earlier change aborted a wake that was already in progress if calibration started while the sensor interlock was latched. This continuation also checks the ordinary, unlatched Alpha path before advancing the wake or servicing recovery. On calibration it resets an in-progress local wake phase and awake-confirmation timer, delays a new attempt, and holds recovery until calibration ends. Non-Alpha code is not changed by this gate. A host test exercises four phases and a mocked recovery service, plus a mutation that removes the new gate. The full Alpha host suite passed locally (58 tests). The extracted functions use mocked inputs, outputs and start control.

Limits: this does not cancel any already queued or transmitted HID/UART/power output, demonstrate physical release, validate recovery after calibration, or resolve the durable pre-arm / profile-transition power-cut issue. Recovery state is deliberately held, not cleared. It does not establish physical sensor behavior, a target build, Studio packaging, or identity-to-board mapping. Do not flash; do not remove build restrictions based on these tests.
