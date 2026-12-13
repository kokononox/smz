# Alpha joint probe — diagnostic only

Based on `wip/alpha-smart-neighbor-tolerance` commit `5702b639545bd677b93e3c8e7e72b2d6f6c1bbbe`. This work is **not firmware ready for use**.

`guard_runtime_alpha_joint_probe()` reads real Guard calibration state; it is not called by the runtime's classifier, interlock, recovery or routes. It returns zero if Alpha is not enabled, if calibration is incomplete, or if no unique robust candidate exists. Results are diagnostic and MUST NOT authorize routes or sensor recovery. Existing independently classified interlock and recovery remain unchanged.

Experimental assumptions: +/-10 lux per axis from the latest centers, L-infinity distance, measured calibration tolerances treated as bounds for error comparisons. These assumptions and tolerance quality require design and hardware validation. Unknown scenes cannot be reliably excluded by two sensors alone. Center updates are not provided by this probe.

Host checks from repository root:

```
gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=1 -Ifirmware/abvm/include -Ifirmware/abvm/pico firmware/abvm/pico/guard_runtime.c firmware/abvm/tests/abvm_dual_guard_alpha_runtime_smoke.c -o /tmp/alpha-base && /tmp/alpha-base
gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=1 -Ifirmware/abvm/include -Ifirmware/abvm/pico firmware/abvm/pico/guard_runtime.c firmware/abvm/tests/alpha_joint_guard_probe_smoke.c -o /tmp/alpha-probe && /tmp/alpha-probe
gcc -std=c11 -Wall -Wextra -Werror -DABVM_ALPHA_MODE=0 -Ifirmware/abvm/include -Ifirmware/abvm/pico -c firmware/abvm/pico/guard_runtime.c -o /tmp/guard-nonalpha.o
```

Remaining before activation: coordinated actual classifier, hysteresis, interlock, partial-calibration policy and five-second one-sensor recovery; stale pairs, alarm/manual restart, safe transactional persistence, full software regression, board tests. Larger recognition ranges can suppress the existing independent recovery trigger, so never just swap in the probe.
