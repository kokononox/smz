# Experimental joint Alpha: misleading scenes (host-only)

Base commit e40c5408087b84089df7295283d04bbedea8d241. Do not flash or deploy; the experimental firmware build block is unchanged. Guard and recovery are linked using separate host-only flags, as in the existing real-store fixture. Sensors, timing, VM and flash are simulated. These are fixed synthetic examples, not measurements or an estimate of field failure rate.

Run from the repository root:

```
python firmware/abvm/tests/test_alpha_joint_misleading_guard.py -v
python firmware/abvm/tests/test_alpha_joint_misleading_recovery.py -v
```

- All nine profiles calibrated. A scene externally described as unrelated, but producing the same two sensor readings as profile 1, is indistinguishable to Guard and causes no uncertainty stop. Its physical identity is a test label, not a sensor input.
- With profile 1 initially at (10,20) lux and noise tolerance 2 lux, a different scene producing (14.5,20) is recognized as profile 1; the real host Guard + experimental recovery + real store fixture updates primary center to 14.5 in RAM after 5 seconds. On Guard stop the mocked flash stores it, and reboot restores 14.5. This illustrates a risk, not proof that a particular physical scene produces that pair.
- In that same fixture, input (14.5,20), then (19,20), then (23.5,20), each stable through a 5-second capture, causes sequential primary-center updates 10 -> 14.5 -> 19 -> 23.5. A fresh centered sample clears the recovery latch after each capture. Each change is within the moving +/-10-lux joint candidate cap, but accumulated movement is 13.5 lux from the initial center. The final center persists in the flash model after stop and reboot. This is a synthetic path, not proof of physical likelihood.
- In the Guard fixture with separated profiles, a primary offset of +10.0 lux was a match while +10.1 was not; the latter stopped the VM after one second with fresh data. A pair matching another calibrated profile was recognized as that profile with no uncertainty stop. Actual route policy, physical USB/HID, buzzer and start button are not exercised.

No firmware fix is claimed. The moving cap is not an absolute cumulative-drift limit. Mitigation needs explicit safety/availability tradeoff and physical measurements; two optical values alone cannot prove scene identity. Additional constraints or independent evidence must not silently weaken fail-safe behavior.
