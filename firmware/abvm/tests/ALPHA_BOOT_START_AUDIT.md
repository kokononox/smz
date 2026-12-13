# Host-only boot start audit — gaps remain

Base: 61716dd37de3b2aaf23f71e64cd37b8291d8ad13. Do not build or flash. No runtime code was changed in this audit. The user requires no automated movement for an unrecognized scene after a power cut, followed by manual calibration of the affected location only — no automatic recalibration of all nine.

Run:

    python3 firmware/abvm/tests/test_alpha_boot_start_audit.py -v
    python3 firmware/abvm/tests/test_alpha_combined_preflight_recal.py -v

First test extracts `start_control` and direct-control snippets verbatim from main.c, links the real experimental Guard with host-only preflight enabled, and uses mock sensors, VM, cycle, HID and mouse. A latched, simulated boot with an unknown pair blocks automatic/manual Guard start. Updating the profile-1 values directly in Guard memory lets a manual start proceed; profile 2 remains unchanged. This direct update is NOT the real manual calibration flow or persistent flash. Separately, a pair becoming unknown while the mocked VM is stopped leaves Guard running: the existing runtime interlock checks a running VM. No physical movement is established.

A further extracted branch demonstrates that while the sensor interlock latch is set, direct `MMOVE` and `KCOMBO` commands can reach mocked actor submission. These are explicit host/interactive controls; it is not established that autonomous movement occurs. Their desired treatment under sensor uncertainty needs an operator decision. Input-release operations must remain possible; do not blindly block all direct commands.

The second test invokes the existing host recalibration integration with the new preflight flag enabled. It exercises capture/store/recovery with mocked sensors, flash, VM and buttons. This older fixture includes a test showing its RAM recalibration latch clears on reboot; whether persisted fault history is required is a product policy question, not proof that all profiles must be recalibrated. This is not a complete power-cycle + unknown scene + main-loop + manual capture + durable readback + all-actuators test. It does not implement the remaining safety gates, prove freshness between check and actuation, or resolve optical-lookalike, wake, cycle, pending HID, or timing risks.

The existing experimental firmware build prohibition remains. Host tests do not establish safety on hardware.
