# Dual-photocell experiment

The firmware reads and manually calibrates two bare LDRs. They remain separate
from the two BH1750 sensors; both LDRs are used together only as an ambiguity
adjudicator and do not replace the nine-position BH1750 classifier.

## Wiring

The existing photocell remains on **GPIO GP28 / ADC2** (physical Pico pin 34).
The second channel is proposed on **GPIO GP27 / ADC1** (physical Pico pin 32);
confirm that this matches the actual board wiring before connecting hardware.

```text
Pico 3V3 OUT (physical pin 36) -> LDR 1 -> ADC junction 1 -> 10 kΩ -> GND
                                                        └-> GPIO GP28 (physical pin 34)
Pico 3V3 OUT (physical pin 36) -> LDR 2 -> ADC junction 2 -> 10 kΩ -> GND
                                                        └-> GPIO GP27 (physical pin 32)
```

Do not confuse GPIO names with physical header numbers: physical pin 27 is GP21
(the existing BH1750 SCL line), physical pin 28 is GND, and physical pin 32 is
GP27. Use 3V3, never 5 V, on either ADC divider. Power down USB before changing
wires.

## Telemetry and calibration

- Firmware samples both ADC channels every 25 ms and keeps an independent
eight-sample moving average for each.
- `PHOTO?` reports both 12-bit ADC counts, estimated millivolts based on 3.3 V,
and sample ages. Millivolts are estimates, not calibrated measurements.
The response fields are `adc`, `mv`, `age`, `adc2`, `mv2`, and `age2`; legacy
single-channel replies remain accepted by Classroom Studio.
- A bare LDR cannot report whether it is physically connected; this is raw ADC
telemetry, not a sensor-presence check or Lux conversion.
- The separate `Photocell Experiment` Classroom Studio build displays both
channels in the read-only Status tab. Older firmware remains parseable but
reports no data for the second channel.
- During the existing five-second paired-BH1750 manual light calibration, the
firmware captures a separate median ADC center for each LDR (minimum 40 paired
samples). Both centers and their tolerances are saved per profile in flash
record version 12; version 11 records load with their existing calibration
preserved, while the new LDR2 fields start empty. The second LDR starts with the
profile's existing LDR1 tolerance and retains its own saved tolerance on
subsequent captures.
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

## Planned upgrade — three photocells and Classroom Studio sync

- Extend the photocell path from two channels to three; confirm the third channel's actual GPIO/ADC wiring before implementation rather than assuming a pin.
- In Classroom Studio, synchronize the third photocell's live reading, freshness/status, and selected environment in the **Status** tab with the firmware telemetry.
- In **Profiles**, expose the third photocell's per-environment calibration data and an editable tolerance, alongside the existing photocell profile fields; profile values, saved project data, and firmware transfer/export must stay in sync.
- Add tests for three-channel telemetry parsing/display and profile/tolerance save-load-export round trips. This is a planned upgrade, not implemented or hardware-verified.
