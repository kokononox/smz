> Historical baseline: superseded on the mouse-stop-priority WIP branch. See `ALPHA_UART_STOP_PRIORITY_WIP.md` for current behavior.

# UART release queue characterization — host-only, not a fix

Base: 902559c2facc54ea1114c3029f2f03ea0fa676e8. Target firmware remains prohibited; do not flash. User permits a small mouse movement solely to wake a sleeping computer before the scene can be recognized; this does not permit other automated work in an unknown scene.

`python3 firmware/abvm/tests/test_alpha_uart_release_queue_audit.py -v` compiles the real `arm_uart_mouse.c` and VM source against a fake UART. After probe, it submits two synthetic internal MMOVE commands without servicing the UART. The first is the in-flight transmit buffer and the second is deferred. It calls `arm_uart_mouse_release_all`, discards the completion, and services the UART. One MMOVE frame is transmitted after release, then one HALT frame; the deferred second MMOVE does not get sent. The synthetic command happens to use the same form as the permitted wake pulse; the test characterizes the transport, not wake policy.

This proves only fake-UART frame ordering under these conditions, not physical motion, physical button release, the full guard, a USB report, or all timings. `release_all` clears deferred work and stops the human-path generator but sets HALT pending behind an in-flight frame. Already transmitted/partially transmitted bytes and lost acknowledgements need separate analysis; blindly clearing or replacing a partial UART frame could corrupt the protocol or prevent a safe release. Gate before the first non-wake output and handle queued/in-flight work explicitly. Tests for this branch record the existing behavior and must not be mistaken for a resolved issue.
