# Alpha independent sensors — work in progress

This branch is NOT a firmware release. The prototype in
`firmware/abvm/pico/alpha_independent_sensor.h` is not included or called by the
runtime, persistence layer, Studio, or build. Do not flash or deploy it.

The isolated smoke test can be run with:

```sh
cc -std=c11 -Wall -Wextra -Werror -Ifirmware/abvm/pico \
  firmware/abvm/tests/alpha_independent_sensor_smoke.c -o /tmp/alpha-independent
/tmp/alpha-independent
```

Before any release: connect calibrated per-sensor centers/tolerances and fitting
to all classifier paths, implement/version transactional flash storage and safe
legacy handling, implement uninterrupted five-second recovery and persistence,
review guarding transitions and hysteresis, update Studio/descriptor contracts,
add persistence/power-loss and end-to-end tests, run actual Alpha CI and hardware
checks. Legacy paired-ellipse tolerances cannot be recovered as independently
measured sensor tolerances: do not silently relabel them. Until an explicit
migration policy is validated, require safe recalibration or safe blocking.
The experiment needs a deliberate noise/spread policy and loss/staleness reset.
