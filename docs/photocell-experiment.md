# Photocell telemetry experiment

This branch adds read-only telemetry for one bare 5 mm LDR. It does not feed the
nine-position classifier and does not change the existing BH1750 path.

## Wiring

Use the Pico's **GPIO GP28 / ADC2**, which is physical header pin 34:

```text
Pico 3V3 OUT (physical pin 36) -> LDR -> ADC junction -> 10 kΩ -> GND
                                                    └-> GPIO GP28 (physical pin 34)
```

Do not confuse GPIO names with physical header numbers: physical pin 27 is GP21
(the existing BH1750 SCL line), and physical pin 28 is GND. Use 3V3, never 5 V,
on the ADC divider. Power down USB before changing wires.

## Telemetry and display

- The firmware samples the ADC at 25 ms intervals and keeps an eight-sample
  moving average.
- `PHOTO?` returns the 12-bit ADC count, an approximate millivolt value based on
  3.3 V, and sample age. The millivolt display is an estimate, not a calibrated
  measurement.
- A bare LDR cannot report whether it is physically connected; this is raw ADC
  telemetry, not a sensor-presence check or Lux conversion.
- The separate `Photocell Experiment` Classroom Studio build displays this data
  in the read-only Status tab. The standard build does not include the card.

## Acceptance boundary

Host-side protocol and ADC-driver tests cover the contract. The hardware divider,
noise, and usefulness for separating any of the nine positions still require
measurement on the actual Pico and LDR. Do not enable classifier use until those
samples are reviewed.