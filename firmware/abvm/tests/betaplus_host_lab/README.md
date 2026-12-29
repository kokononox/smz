# BetaPlus recovery host lab — incomplete, not firmware

This directory holds isolated host-only experiments, not a build and not a
replacement for Alpha. Do not flash, deploy or enable on a device.

The C gate models the continuous 3-second quorum decision for the frozen last
verified profile. It requires the caller to provide independently validated
freshness, stability, ambiguity, held-input state and anchor-specific votes.
The same two or more votes must persist in the window. In particular, ADC
freshness does not detect a physically disconnected LDR, and two or three
optical votes do not prove scene identity. `max_gap=250` is a test parameter,
not a product decision. The gate cannot stop the VM, release HID, confirm
scene identity, persist data, or authorize outputs. It is not wired to Pico.
It is compile-gated to host-only tests.

`transaction_model.py` is an abstract protocol illustration for a pending
pair record; it assumes atomic writes and does not test the real flash format.
`policy.py` is an earlier separate model, not an implementation of that
transaction. On failed post-write recheck it does not model rollback; do not
interpret it as satisfying the durability protocol.

The `partial-driver.patch` is a preserved, incomplete, default-off experiment
against commit 4d8d2e33fd82dad8996b22fe855a5d4f72a30b34. It is NOT applied
by adding these lab files. GP26/27/28 use and actual wiring require physical
verification before any device test. Third-channel calibration, fresh/unique
vote extraction, output release, safe continuation, real transactional flash,
Studio, migration, integration and hardware tests remain open.

Run from this directory:

```
cc -std=c11 -Wall -Wextra -Werror -pedantic -DBETAPLUS_HOST_ONLY=1 \
  recovery_gate.c test_recovery_gate.c -o /tmp/betaplus-gate
/tmp/betaplus-gate
python3 -m unittest -v test_policy test_transaction_model
```

`test_buff_sound_collision.py` forces an overlap using the actual host-built VM,
C buff scheduler and HID actor. It observes BUSY for the sound response while
BUFF lane 253 holds a key. The harness retries the saved response after key
release and checks one cast and one response. The test deliberately skips the
production checkpoint and supplies its own retry: it does NOT implement or test
firmware arbitration, nor pause, stop, release-all, optical preemption, timing
bounds, hardware or the proposed UI. Production's current VM dispatch stops on
BUSY, so this experiment must not be enabled as firmware behavior.

`deferred_key_lab.c` is a compile-guarded single-event host model, not linked
into firmware. Its test forces a Catch response into BUSY and exercises the real
VM's pause/resume, stop, fresh route, one interrupt-and-resume route, USB-offline
and altered-PC cases. It requires the test caller to assert that USB is ready,
keyboard is free **and release is confirmed** before retry. The last is an
assumption, not a signal currently exposed by the HID API. It does not prove
all multi-lane, cancel, error, timing, priority, queue lifetime, HID delivery or
hardware scenarios.

A separate fault-injection probe of the unchanged HID actor found that
`hid_keyboard_locked()` does not include the pending RELEASE_ALL report and
`hid_keyboard_submit()` can accept a key while that report is pending. If the
stub rejects the release report and accepts the subsequent press in the same
service call, the press is observed first. This is a controlled host scenario,
not a hardware observation. The new overlap behavior must not be wired in until
release ordering and acknowledgement semantics are corrected and verified.
Run both collision probes with:

```
python3 -m unittest -v firmware/abvm/tests/betaplus_host_lab/test_buff_sound_collision.py
```
