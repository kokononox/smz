# Alpha partial-calibration joint Guard lab — host-only

Base: 97afb37b0c5efb11043a44ee9b892718b140cefd. This is not a firmware build, release, or permission to flash. The power-loss pre-arm project is out of scope. Beta is unchanged.

When ABVM_ALPHA_JOINT_EXPERIMENT is enabled in this host experiment, Guard's pair match, unique decision, and sensor interlock use the same joint comparison over fully captured pairs even if not all nine profiles are calibrated. Different axis masks or empty masks produce no decision. The public diagnostic probe still refuses incomplete calibration. The legacy non-experimental path is unchanged. Existing build gates remain: the recovery experiment is not integrated into device firmware.

The host-only fixture checks an individual-axis conflict resolved by the combined readings, incomplete axis masks, an unknown axis, genuine pair ambiguity with two captured profiles, fresh versus stale debounce, and the stop event. It uses synthetic mocked samples; the test cannot distinguish an uncaptured physical scene with the same readings as a captured scene. Nor does it validate real USB/HID, the main loop, calibration/recovery/preflight consistency, flash, buzzer, timing, or real hardware. The independent preflight and recovery assumptions still require reconciliation; do not enable selective flags for firmware or lift the build gate. Recognition of a captured pair is not proof of physical scene identity.

Run: `python3 -m unittest discover -s firmware/abvm/tests -p 'test_alpha*.py' -v`. Locally 59 tests passed; this is not a target build.
