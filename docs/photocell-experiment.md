# Photocell experiment

## Active upgrade status

The completion work is tracked on `feat/three-photocell-completion`, based on
`feat/bh1750-candidate-restricted-photocells` at `cd5d973`. Phase 0 baseline
contracts pass. Phase 1 is complete: profile-model fields and editable UI for
photocells 2 and 3, plus a persistence round-trip/legacy-compatibility contract,
are implemented. Phase 2 has started with v9 compiler/verifier and C Guard
parsing, plus a v12→v13 Flash migration and atomic three-channel storage API.
Host tests verify the v9 reader and migration. The v9 parser deliberately
refuses to use the older two-photocell adjudication policy; the required 2-of-3
vote is not implemented yet. Workflow run [47582357781](https://github.com/kokononox/smz/actions/runs/47582357781)
passed Windows and Pico jobs before these latest parser/migration changes. The
latest Windows/Pico workflow run [47583301095](https://github.com/kokononox/smz/actions/runs/47583301095)
passed both jobs; the Pico job now executes the triple-photocell reader and
Flash migration host smokes. Its 30-file UF2 batch still uses the older v8
smoke descriptor, not a final three-photocell runtime.
Studio export/synchronization, runtime voting, and on-device three-channel
calibration are not yet connected. Workflow run
[47581848529](https://github.com/kokononox/smz/actions/runs/47581848529)
passed its Windows and Pico jobs. Its artifacts still use the old smoke-runtime
contract and are not the final three-photocell build. Export and board
synchronization, firmware calibration and runtime adjudication remain for
Phases 2–5. The Persian work order in
[`docs/dual-bh1750-work-order-fa.md`](dual-bh1750-work-order-fa.md) is the
upgrade ledger and must be updated after each phase. Do not describe the
current artifact as a complete three-photocell build. Day/night mode remains
out of scope.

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
- In the earlier baseline, during the existing five-second paired-BH1750 manual light calibration, the
firmware currently captures a separate median ADC center for each of the first
two LDRs (minimum 40 paired samples). Both centers and their tolerances are
saved per profile in flash record version 12; version 11 records load with
  their existing calibration preserved, while the new LDR2 fields start empty.
  The completion branch now defines Flash v13 with a v12-compatible migration
  and storage API for all three channels; physical calibration and export do
  not yet use this API, so the third LDR's profile workflow remains incomplete.
- Calibration completion reports `photocell-adc` / `photocell-tolerance` and
`photocell2-adc` / `photocell2-tolerance` separately.
- An on-device calibration stores the measured BH1750-pair center even when
  its M/Δ ellipse overlaps another profile. The overlap is retained as data;
  calibration is not rejected merely because the primary sensors are
  ambiguous.
- At runtime, the two BH1750 readings form the primary candidate set. A single
  matching profile wins without consulting the LDRs. If multiple BH1750
  profiles match, both fresh photocell readings may narrow only that candidate
  set; every remaining candidate must have both LDRs calibrated, and exactly
  one must match both photocell ranges. If no BH1750 profile matches, the
  photocells cannot invent one. Missing, stale, incomplete, or disagreeing
  photocell evidence leaves the result unresolved; one LDR alone never
  resolves ambiguity.

## Acceptance boundary

Host-side tests cover dual-channel telemetry, paired manual capture, and joint
adjudication (including disagreement, missing input, and BH1750 precedence).
The second-channel wiring, divider noise, and usefulness for separating any of
the nine positions still require measurement on the actual Pico and LDRs.

## Three-photocell upgrade — phased implementation

- **Phase 1 — live telemetry (implemented in this branch):** sample the third
  channel, include its ADC/millivolts/age in `PHOTO?`, parse legacy and
  three-channel replies, and display the channel in Classroom Studio's
  read-only **Status** tab. The GP26 mapping is provisional until wiring is
  checked on the actual board.
- **Phase 2 — profiles and synchronization (in progress):** compiler/verifier
  and Guard parsing support v9 with independent centers, tolerances, and
  calibration flags for all three photocells. Flash v13 migration preserves
  v12 data and adds atomic triple-channel storage; a C smoke ensures v9 does not
  silently fall back to the older two-photocell policy. Studio export/sync,
  physical calibration, and runtime integration remain incomplete.
- **Phase 3 — adjudication and recovery (not implemented):** use a two-of-three
  photocell vote when a photocell is ambiguous, implement the requested
  five-second self-repair behavior, and address intermittent Game-environment
  transitions in both firmware variants.
- **Phase 4 — shift check (not implemented):** add the Status-tab shift-check
  enable/disable control with default ON. The separate day/night shift-mode
  switch remains deferred pending explicit authorization.
- Add profile/tolerance save-load-export round-trip tests and verify all
  channel wiring and behavior on the actual Pico before production use.
