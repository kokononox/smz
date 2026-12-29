# Release ordering experiment — host only

This is not a firmware change, build, fix approval, or evidence of USB host
receipt. Do not flash or deploy. It dynamically creates a temporary,
compile-guarded candidate from the current `pico/hid_keyboard.c`, leaving the
production actor unchanged. The script intentionally refuses to run if its
expected source fragments have changed.

Run from any directory in this checkout:

```
python3 firmware/abvm/tests/betaplus_host_lab/run_release_order_lab.py
```

The baseline executable reproduces an injected report-submission failure in
which a press is accepted before the empty report. In a separate executable,
the candidate temporarily gates regular, live, trigger, mirror, and locked
paths while a release or its pending completion remains; service returns after
attempting the empty report. Tests cover three consecutive stub rejections,
offline/not-ready followed by readiness, aborted active action with completion,
and repeated release requests. They test call ordering in one host process,
not timing, multi-core synchronization, physical input state, VM integration,
or an actual USB device.

A successful `tud_hid_keyboard_report()` means the stack accepted a report,
not that a host received, processed, or acknowledged it. Endpoint loss after
acceptance, host reset/re-enumeration, timing/locking contracts, cancellation,
persistent keys and other actor users need separate analysis. The deferred
queue must not be connected to firmware on this evidence. Actual interface
completion/reconnect semantics must be verified before treating a release as
confirmed. The experiment does not implement the buff feature.
