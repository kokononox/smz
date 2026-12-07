# Photocell experiment

## Active upgrade status

The completion work is tracked on `feat/three-photocell-completion`. Profile
fields, three-channel Studio export/sync, Flash v13 migration, and the v9
two-of-three runtime vote are implemented. Workflow run
[47589647726](https://github.com/kokononox/smz/actions/runs/47589647726)
passed before the current recovery/Game changes. Phase 3 is now implemented:
supervised five-second recovery updates only ambiguous inputs in the
already-confirmed active profile, rejects unstable windows, and defers atomic
Flash persistence until Guard stops. A shared Guard fix clears the rejected
Game latch so later observations can be evaluated again. Host tests pass, and
workflow run [47634948491](https://github.com/kokononox/smz/actions/runs/47634948491)
passed both Windows and Pico jobs. Phase 4 is now implemented, and run
[47636268902](https://github.com/kokononox/smz/actions/runs/47636268902) passed
both Windows and Pico jobs.

Manual physical calibration of all three LDRs, project-specific Windows/UF2
packaging, and board acceptance remain open. Phase 6 is implemented through
Native export and runtime bank selection: Studio v16 keeps operational routes
in independent Day/Night banks and shared routes common; Native UF2 validates
and compiles both banks, while unsupported single-bank legacy exports remain
blocked. Workflow run
[47665971867](https://github.com/kokononox/smz/actions/runs/47665971867)
passed both Windows and Pico jobs on commit `6cd4df9`. The actual project UF2
has not yet been flashed or accepted on hardware. The Status-tab shift-check
enable/disable control is implemented; new workspaces default to ON while
older `.amsj` projects retain their prior identity-only behavior.
Workflow artifacts are experimental smoke builds, not a final project-specific
three-photocell release. Phase 7 now builds and verifies a flat 30-image
bank-aware smoke package: the index records the exact ABP hash, while the
packager reads each UF2 slot and confirms the embedded program matches both
the source ABP and firmware manifest. Workflow run
[47667062431](https://github.com/kokononox/smz/actions/runs/47667062431)
passed both Windows and Pico jobs; its artifacts are smoke-only and do not
contain the user's project. Verify GP28/27/26 wiring and behavior on the actual
Pico before deployment. The Persian work order in
[`docs/dual-bh1750-work-order-fa.md`](dual-bh1750-work-order-fa.md) is the
upgrade ledger. The physical day/night selector interlock is Phase 5 and is implemented in
commit `2eade21`; workflow run [47647837091](https://github.com/kokononox/smz/actions/runs/47647837091)
passed on Windows and Pico. Physical wiring/behavior on the board remains
unverified. Phase 6 keeps schedule, identity, Startup, and
`SwitchToDay`/`SwitchToNight` shared. Existing calibration migrates to the Day
bank; Night starts uncalibrated, with no cross-bank fallback. The v14 Flash
migration, Studio v16 banks, Native UF2 export, and firmware bank selection
are implemented; CI passed. The 30-image smoke-package gate also passes, while
project-specific UF2 packaging/flashing and physical board acceptance remain
outstanding.

The firmware reads and manually calibrates bare LDRs. They remain separate
from the two BH1750 sensors; the LDRs are used only as ambiguity evidence and
do not replace the nine-position BH1750 classifier.

## Wiring

The existing photocell remains on **GPIO GP28 / ADC2** (physical Pico pin 34).
The second channel is proposed on **GPIO GP27 / ADC1** (physical Pico pin 32).
The third firmware channel is provisionally mapped to **GPIO GP26 / ADC0**
(physical Pico pin 31); verify the actual board wiring before deployment.

```text
Pico 3V3 OUT (physical pin 36) -> LDR 1 -> ADC junction 1 -> 10 kΩ -> GND
                                                        └-> GPIO GP28 (physical pin 34)
Pico 3V3 OUT (physical pin 36) -> LDR 2 -> ADC junction 2 -> 10 kΩ -> GND
                                                        └-> GPIO GP27 (physical pin 32)
Pico 3V3 OUT (physical pin 36) -> LDR 3 -> ADC junction 3 -> 10 kΩ -> GND
                                                        └-> GPIO GP26 (physical pin 31)
```

Do not confuse GPIO names with physical header numbers: physical pin 27 is GP21
(the existing BH1750 SCL line), physical pin 28 is GND, and physical pin 32 is
GP27. Use 3V3, never 5 V, on either ADC divider. Power down USB before changing
wires.

## Telemetry and calibration

- Firmware samples all three ADC channels every 25 ms and keeps an independent
eight-sample moving average for each.
- `PHOTO?` reports 12-bit ADC counts, estimated millivolts based on 3.3 V, and
sample ages for the available channels. Millivolts are estimates, not
calibrated measurements. The new reply adds `adc3`, `mv3`, and `age3`; previous
single- and dual-channel replies remain accepted by Classroom Studio.
- A bare LDR cannot report whether it is physically connected; this is raw ADC
telemetry, not a sensor-presence check or Lux conversion.
- The separate `Photocell Experiment` Classroom Studio build displays the
channels available from the firmware in the read-only Status tab. Older
firmware remains parseable and reports no third-channel data.
- In the earlier dual-photocell baseline, the five-second paired-BH1750 manual
  calibration captured separate centers for the first two LDRs in Flash v12.
  The active completion branch defines Flash v13 with a v12-compatible
  migration and atomic storage for all three channels. Studio sync/export uses
  the v13 channel fields; a full manual on-device calibration flow for LDR3
  and physical verification remain pending.
- Calibration completion reports `photocell-adc` / `photocell-tolerance` and
`photocell2-adc` / `photocell2-tolerance` separately.
- An on-device calibration stores the measured BH1750-pair center even when
  its M/Δ ellipse overlaps another profile. The overlap is retained as data;
  calibration is not rejected merely because the primary sensors are
  ambiguous.
- In the active v9 runtime, the two BH1750 readings form the primary candidate
  set. A unique paired match takes precedence. If several profiles match,
  three fresh LDR channels vote independently; exactly one profile with at
  least two votes may be selected, and only from the BH1750 candidate set.
  Missing, stale, uncalibrated, or split-vote channels abstain. Photocells do
  not choose a new profile when the paired candidate set is empty. If fresh
  paired BH1750 readings remain outside every calibrated Lux range and its
  configured tolerance margin for three distinct samples, Guard pauses the
  macro, releases held actors, and keeps the active profile and VM step. This
  is an out-of-range reading, not a stale/communication timeout. Recovery
  always requires twelve stable samples followed by eight verified samples;
  at every sample the same saved-calibration BH1750 axis support and a
  two-of-three LDR majority must corroborate the active profile. The temporary
  overlay is bounded to three times the saved tolerances. It preserves the
  supporting BH center and does not move an axis within its projected saved
  range. Evidence of a different uniquely matching BH profile blocks recovery.
  These checks cannot identify every uncalibrated scene. The saved
  calibration is never changed, and the temporary overlay is cleared when
  Guard stops or restarts. If both BH1750 axes are out of range, the LDRs alone
  cannot authorize recovery; Guard remains paused until the required evidence
  returns. Resume continues at the same VM step, without skipping or replaying
  macro instructions.

## Acceptance boundary

Host-side tests cover dual-channel telemetry, paired manual capture, and joint
adjudication (including disagreement, missing input, and BH1750 precedence).
The second-channel wiring, divider noise, and usefulness for separating any of
the nine positions still require measurement on the actual Pico and LDRs.

## BH1750 out-of-range recovery validation

- This is distinct from stale samples or an I²C communication timeout. Only a
  fresh paired reading outside all calibrated BH1750 profile ranges and the
  active profile's hysteresis margin counts as an out-of-range condition.
- Three distinct out-of-range samples pause the macro and release held actors;
  the active profile and VM instruction remain unchanged.
- Automatic recovery always requires twelve distinct, stable paired samples
  followed by eight additional verified samples. At every sample, at least one
  BH1750 axis must uniquely support the active profile using saved calibration
  AND a two-of-three LDR vote must corroborate that profile. The twelve samples
  build a bounded, RAM-only center overlay; the eight verification samples must
  also uniquely match the active paired profile using that overlay. A return to
  the original calibrated range cannot bypass the twelve-sample stage.
- The saved BH1750 calibration is not modified. If both axes are out of range,
  or the required LDR/axis evidence is absent, Guard remains paused. Successful
  recovery resumes the same VM instruction; it never skips or replays a step.
- Host coverage is in `abvm_guard_v9_runtime_smoke.c`; actual sensor drift,
  recovery timing, and board behavior still need Pico acceptance testing.

## Three-photocell upgrade — phased implementation

- **Phase 1 — live telemetry (implemented in this branch):** sample the third
  channel, include its ADC/millivolts/age in `PHOTO?`, parse legacy and
  three-channel replies, and display the channel in Classroom Studio's
  read-only **Status** tab. The GP26 mapping is provisional until wiring is
  checked on the actual board.
- **Phase 2 — profiles and synchronization (implemented; physical acceptance
  pending):** compiler/verifier and Guard parsing support v9 with independent
  centers, tolerances, and calibration flags for all three photocells. Studio
  export/sync and Flash v13 migration preserve v12 data and store all channels
  atomically. Runtime uses a two-of-three vote only to resolve candidates
  already admitted by the BH1750 pair. Manual three-channel calibration and
  on-board acceptance remain open.
- **Phase 3 — adjudication and recovery (implemented; CI passed, board
  validation pending):** supervised five-second recovery repairs only
  out-of-range inputs for the confirmed active profile, requires fresh aligned
  readings and stable samples, and rejects the whole update if any target is
  unstable. Changes remain in RAM until Guard stops, then persist atomically.
  The common Guard no longer latches a rejected `game-not-expected` observation
  as an active scene. Host regression tests cover both fixes.
- **Phase 4 — shift check (implemented; CI passed on Windows and Pico):** the Status
  tab exposes an enable/disable control that defaults ON for new workspaces.
  Older `.amsj` files without shift settings and legacy single-script imports
  stay OFF to preserve prior behavior. The UI explains the Desktop/Startup
  root checks, switch routes, and Windows usernames required for Native UF2.
  No separate day/night mode switch was added.
- **Phase 5 — physical shift-mode interlock (implemented locally; host tests
  passed, CI and board validation pending):** the existing schedule windows and
  `SwitchToDay`/`SwitchToNight` routes stay authoritative and run before the
  interlock. After the expected Windows identity is confirmed, the active-low
  selector on GP0 must match the scheduled day/night mode. An unstable or
  mismatched selector releases held actors, pauses macro execution, and raises
  the existing watchdog-style alarm; Resume performs a fresh check. Manual
  calibration remains available, and schedule gaps keep their current
  `gap-ignored` behavior. GP0 open means day and closed-to-GND means night,
  debounced for 50 ms. Separate per-shift calibration banks and complete
  per-shift macro bundles are not part of this increment.
- Add profile/tolerance save-load-export round-trip tests and verify all
  channel wiring and behavior on the actual Pico before production use.
