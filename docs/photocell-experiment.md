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
  matching profile wins without consulting the LDRs. If multiple profiles
  match, both fresh photocell readings may narrow only that candidate set;
  every remaining candidate must have both LDRs calibrated, and exactly one
  must match both photocell ranges.
- If sensor 1 has drifted outside or across the pair candidates, the projected
  sensor-2 reading may recover a state only when it independently identifies
  exactly one calibrated profile and both fresh photocells confirm that same
  profile. Photocells alone, or a sensor-2 value shared by multiple projected
  profiles, cannot invent a state. Missing, stale, incomplete, or disagreeing
  evidence remains unresolved; one LDR alone never resolves ambiguity.
- While Guard remains on a state uniquely identified by both BH1750 sensors,
  a stable two-second window may supervise both photocell centers. New centers
  initialize from the window median; existing centers move gradually by at
  most 8 ADC counts per accepted window. The two photocells are updated
  together, their tolerances stay fixed, and an update that would make their
  complete two-channel fingerprints identical is rejected.
- When sensor 1 is recovered through unique sensor-2 evidence plus both
  photocells, a stable two-second window nudges only sensor 1's projected
  center by at most 0.8 Lux; sensor 2's center and all tolerances stay fixed.
  Updates are held in RAM during Guard and persisted only after Guard stops.

## Acceptance boundary

Host-side tests cover dual-channel telemetry, paired manual capture, joint
adjudication (including disagreement, missing input, BH1750 precedence, and
sensor-1 rescue), supervised center learning, bounded drift correction, and
deferred persistence. The second-channel wiring, divider noise, and usefulness
for separating any of the nine positions still require measurement on the
actual Pico and LDRs.

## Pico key punctuation

Native `Keystroke`, `KeyDown`, and `KeyUp` commands accept the selected comma,
hyphen, period, slash, semicolon, equals sign, square brackets, backslash,
apostrophe, and colon. Colon is sent as Shift+Semicolon on a US HID layout.
The curly apostrophe option (`’`) aliases the physical apostrophe key; USB HID
does not emit the Unicode right-single-quotation-mark character itself.
