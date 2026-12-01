# Dual-photocell telemetry experiment

This branch adds read-only telemetry for two bare LDRs. They remain separate
from the two BH1750 sensors and do not yet feed the nine-position classifier.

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

## Telemetry and display

- Firmware samples both ADC channels every 25 ms and keeps an independent
  eight-sample moving average for each.
- `PHOTO?` reports both 12-bit ADC counts, estimated millivolts based on 3.3 V,
  and sample ages. Millivolts are estimates, not calibrated measurements.
  The new response fields are `adc`, `mv`, `age`, `adc2`, `mv2`, and `age2`;
  legacy single-channel replies remain accepted by Classroom Studio.
- A bare LDR cannot report whether it is physically connected; this is raw ADC
  telemetry, not a sensor-presence check or Lux conversion.
- The separate `Photocell Experiment` Classroom Studio build displays both
  channels in the read-only Status tab. Older firmware remains parseable but
  reports no data for the second channel.
- Telemetry and Status only: the existing single-photocell ambiguity rule and
  manual calibration are intentionally unchanged in this phase.

## Acceptance boundary

Host-side protocol and ADC-driver tests cover the dual-channel contract. The
second-channel wiring, divider noise, and usefulness for separating any of the
nine positions still require measurement on the actual Pico and LDRs. Do not
enable classifier use until those samples are reviewed.