# Alpha independent sensors — work in progress

This branch is NOT a firmware release. The classifier/recovery prototype in
`firmware/abvm/pico/alpha_independent_sensor.h` is not called by the runtime.
Experimental independent-axis storage is present and host-tested, but is not
connected to runtime calibration or Studio. Synchronized physical calibration
now measures each sensor’s extrema and proposes separate tolerances (maximum
deviation from that sensor’s mean with a 2-lux floor matching the existing
Studio minimum). These are experimental proposals: they are not stored or
used by Guard, and unstable captures still need a rejection policy. Do not flash or deploy this branch.

The isolated smoke test can be run with:

```sh
cc -std=c11 -Wall -Wextra -Werror -Ifirmware/abvm/pico \
  firmware/abvm/tests/alpha_independent_sensor_smoke.c -o /tmp/alpha-independent
/tmp/alpha-independent
```

Before any release: connect calibrated per-sensor centers/tolerances and fitting
to all classifier paths, integrate the optional independent flash extension with calibration and boot,
define a visible recalibration/blocking path for absent independent records,
implement uninterrupted five-second recovery and persistence,
review guarding transitions and hysteresis, update Studio/descriptor contracts,
add persistence/power-loss and end-to-end tests, run actual Alpha CI and hardware
checks. Legacy paired-ellipse tolerances cannot be recovered as independently
measured sensor tolerances: do not silently relabel them. Until an explicit
migration policy is validated, require safe recalibration or safe blocking.
The experiment needs a deliberate noise/spread policy and loss/staleness reset.
The prototype checks spread over the entire capture, including samples evicted
from the bounded median ring; its caller still needs to choose a spread limit.

The unchanged v12 base record remains readable by older firmware. The optional
extension is committed first, then the base, into the alternate sector, and
validated alongside it. Old firmware can erase this extension on a subsequent
write: independent calibration must then be considered absent, never inferred
from the old ellipse. Host simulation is not a power-cut test on real hardware.
