# Work in progress — not for deployment

This branch is an incomplete shift-bank installation prototype. Do not flash or merge it.
It replaces the live Guard bank on a stopped selector change, and blocks a live
bank change until Guard/VM stop. Its host tests cover empty and populated Night,
return to Day, and selector changes during a running Guard.

Not implemented or verified: the complete end-of-round / no-shift-gap handoff,
Windows switch route, bridge revalidation and fresh physical Start, per-required-
profile missing-calibration pause/alarm, power-loss recovery behavior, actual Pico
firmware build, and hardware/USB tests. Existing host tests do not establish any
of those behaviors. The supplied 1.amsj is not available in the current session.
Do not use this branch as production firmware.
