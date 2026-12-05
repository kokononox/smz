# Three-photocell telemetry experiment

This branch adds read-only ADC telemetry for three bare 5 mm LDR voltage
dividers. The channels are kept independent and do not yet vote on the
nine-position classifier or trigger self-repair.

## Wiring

Use one separate divider per LDR. Connect each as:

```text
Pico 3V3 OUT -> LDR -> ADC junction -> 10 kΩ -> GND
                              └------> assigned ADC GPIO
```

| Photocell | ADC channel | GPIO | Pico physical pin |
|---|---:|---:|---:|
| 1 | ADC2 | GP28 | 34 |
| 2 | ADC1 | GP27 | 32 |
| 3 | ADC0 | GP26 | 31 |

Do not confuse GPIO names with physical header numbers. Physical pin 27 is GP21
(the existing BH1750 SCL line), and physical pin 28 is GND. Use 3V3, never 5 V,
on any ADC divider. Power down USB before changing wires.

## Telemetry and display

- Firmware samples each ADC channel every 25 ms and maintains an independent
  eight-sample moving average per channel.
- `PHOTO3?` returns each channel's GPIO, 12-bit ADC count, approximate
  millivolt value, and sample age.
- `PHOTO?` remains available as a backwards-compatible read of photocell 1
  (GP28).
- The `Classroom Studio — Photocell Experiment` build displays three separate
  read-only cards in the Status tab. Values are raw ADC telemetry; millivolts
  are estimates based on 3.3 V, not calibrated measurements or Lux.
- A bare LDR cannot report whether it is physically connected. A missing divider
  may still produce a plausible ADC value, so the cards do not claim sensor
  presence or wiring health.

## Acceptance boundary

Host-side protocol and ADC-driver tests cover all three channels and the legacy
single-channel response. Hardware wiring, channel order, noise, and usefulness
for separating any of the nine positions still require measurement on the actual
Pico and LDRs. The extra photocells remain telemetry-only until those samples are
reviewed and a separate classifier change is implemented and tested.