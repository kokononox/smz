# Alpha independent sensors — work in progress

This branch is **not a firmware release**. The Alpha-only classifier and
recovery are now wired into Guard and physical calibration; the work remains
experimental until the Studio contract review and hardware checks pass. Do not
flash or deploy this branch.

## Implemented on this branch

- Alpha classifies each BH1750 independently using asymmetric recognition
  bounds based on midpoints to the nearest distinct calibrated centers. A
  representable midpoint is left unassigned when possible; distinct centers
  are always preserved. On an outer edge, half the nearest spacing (less one
  tenth of a lux where possible) is used. A single distinct center uses its
  noise-derived tolerance; equal centers share identical ambiguous bounds.
- Stored noise tolerances remain unchanged and continue to govern the five-second
  recovery spread check. The CAL saved serial event includes hexadecimal
  `separation-warning1` and `separation-warning2` profile masks when the fitted
  range is narrower than raw noise/floor or centers coincide. The Studio UI has
  not been updated or verified to surface these masks; this is not a visible UI
  warning guarantee.
- This wider classification can turn drift into a unique conflicting neighbor
  rather than an unclear reading, preventing automatic recovery. Two matching
  sensors can still falsely agree on an uncalibrated scene. Hardware tests and
  an end-to-end Studio/serial contract review are essential before deployment.
- Synchronized five-second physical calibration stores the two measured centers
  and separate tolerances. Tolerance has a 2-lux floor and captures above
  `max(2 lux, 25% of center)` are rejected as noisy. Legacy modes continue using
  the paired ellipse and ignore these proposals.
- Guard may start with incomplete calibration. Start and restart log the two
  calibrated masks as a warning. While any position is missing, only agreement
  between the two uniquely matching axes identifies a calibrated profile;
  hysteresis single-axis retention and automatic sensor recovery are disabled.
  An unknown sample launches no new light-triggered route; a running route is
  stopped on sustained dual uncertainty or conflicting unique readings. Missing scenes can still
  mimic calibrated scenes on BOTH axes: light readings cannot prove scene
  identity. A missing ordered step is not automatically skipped; it can wait
  and the existing watchdog may pause. Studio has not been updated to display
  the masks as per-position status.
- Alpha calibration requires at least eight fresh synchronized pairs covering
  the sample window with no gap over one second. Sparse/late windows are
  rejected rather than giving a spuriously small noise estimate. These bounds
  and the two-lux/25% policy remain provisional until validated on hardware.
- Once all nine positions on both sensors are calibrated, if exactly one
  sensor uniquely confirms the active profile, an ambiguous or
  unmatched partner may be recentered only after five uninterrupted seconds of
  fresh synchronized samples (at least eight samples, no gap over one second,
  and full-window spread within twice that sensor's saved tolerance). Conflicting
  unique readings or two unclear sensors do not trigger recovery.
- The recovered center updates the in-memory classifier immediately. Flash
  writes are deferred until Guard stops to avoid pausing the live sensor loop;
  a power loss before that commit can lose the pending center.
- The optional independent-calibration flash extension remains separate from
  the legacy v12 base record. Older firmware can erase it on a later write;
  absence then requires recalibration, never inferred tolerances from the old
  ellipse.

## Verification

The host-side Alpha and legacy calibration contracts passed locally and in the
branch workflow. The pinned Pico SDK/toolchain workflow also completed a full
Alpha-mode firmware build successfully on commit
`8ab81203224f973a7d5241964b149c83cb740601` ([CI run](https://github.com/kokononox/smz/actions/runs/48991292286)).
This is a WIP build only; no board has been tested.

## Still required before release

- Review and update the Studio calibration/event contract for Alpha's independent
  centers and tolerances; verify the serial UI displays the recalibration block.
- Add flash-extension power-cut/corruption tests and verify behavior on hardware,
  including recovery persistence after Guard stops and reset after stale samples.
- Keep Alpha disabled by default. Never migrate legacy paired-ellipse tolerances
  into independent per-sensor tolerances without a separately validated policy.

## Sensor interlock continuation (experimental)

- One second of sustained dual uncertainty or conflicting unique classifications
  stops the VM, releases actors, inhibits automation and sounds a dedicated
  repeating buzzer. It does not persist a recalibration lock: physical manual
  Start/Stop remain available, and legacy recalibration flags are advisory.
  One unique sensor and one unclear sensor does not trip it.
- Guard classification and watchdog decisions are suspended during the cycle's
  restart, USB-return and Startup phases. Raw light sampling stays active so the
  existing paired desktop-ready check can complete; Guard resumes only after the
  Startup route completes.
- On every Alpha boot or reset, all automatic cycle/wake starts require a
  physical start button press. This conservative default removes the flash-write
  brownout race but also disables automatic power-cut recovery until manually
  started. Even an intentional Pico reset now needs the physical button.
- Incomplete nine-profile calibration continues to disable one-axis recovery.
- The one-second debounce and buzzer are provisional; sensor ambiguity during
  natural transitions may cause false stops. Hardware and end-to-end USB release
  testing is required. Serial START cannot clear a latched safety interlock.
