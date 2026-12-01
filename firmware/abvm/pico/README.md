# Pico bring-up UF2

This is the RP2040 adapter around the native ABVM core. It embeds one verified `program.abp` in a fixed flash slot, so the board remains portable and does not require a PC connection after flashing.

Firmware identity is validated by pinned [`nekirovoix/pico1`](https://github.com/nekirovoix/pico1). The native adapter consumes its canonical configuration to generate TinyUSB VID/PID, manufacturer, product, and a serial number composed from the configured prefix and RP2040 unique ID. CircuitPython storage settings remain in the audit manifest but are not applied: this UF2 has no FAT or USB mass-storage interface.

USB identity is configuration-driven and has no compiled-in VID/PID allowlist. `batch30.json` contains 30 independently validated experimental identities. `build_batch.sh` builds all variants.

## Fast per-project UF2 export

Native builds contain a validated 128 KiB ABP flash slot. GitHub only needs to build a runtime/identity template when firmware changes. Classroom Studio or a browser can replace the project locally without Pico SDK or an ARM compiler:

```bash
python tools/abvm.py compile project.amsj /tmp/program.abp --routes Game Whisper
python tools/abvm_uf2.py runtime-NB01.uf2 /tmp/program.abp project-NB01.uf2
```

The patcher validates UF2 framing, requires exactly one compatible slot, checks capacity, rewrites program length and SHA-256, clears unused slot bytes, and verifies the result before saving. At boot, ABVM still verifies the ABP CRC, SHA, format, resources, and opcodes.

## One-way mirror receiver on client boards

The 30 `batch30.json` native runtime identities include the same lightweight
one-way mirror receiver. Classroom Studio exports the selected identity with
the current project ABP patched into it; there is no second client UF2 to
install or copy beside the project output.

For a client board, wire the master's UART1 TX on GP8 to the client's UART1 RX
on GP9 and connect grounds. The current client runtime listens at 1 Mbaud and
does not transmit acknowledgements. Hold the existing Pause/Resume button on
GP3 and Start/Stop button on GP4 together for three seconds to enter or leave
receive mode; their individual actions are consumed for that chord. GP6 gives a
two-note entry confirmation and a distinct exit tone. Entering receive mode
stops local macro/Guard execution, releases local inputs, and forwards received
keyboard and mouse reports over USB HID. A 350 ms receive timeout releases any
held keys or mouse buttons if the link stops. Leaving receive mode does not
restart a macro automatically; use the normal start control when ready. The
current boot's scheduled-wake phase is also suspended; reboot to reload its
in-memory schedule state.

The receiver uses frame version 1 from the one-way mirror link: CRC-checked
state snapshots carry keyboard state and mouse buttons, while relative mouse
movement and wheel events are forwarded directly. UART framing and malformed
event handling have a host-side smoke test in CI. Hardware acceptance is still
required for the GP3/GP4 chord, USB mouse enumeration, and end-to-end one-client
latency.

## Safety boundary

The image exposes TinyUSB CDC and a real HID keyboard actor. `RMOUSE` is routed to the ARM board over UART0 on GP16/GP17 at 57600 baud with checksum framing. Relative motion completes only after `OK|MMOVE`; malformed replies, ARM errors, RX overflow, and ACK timeout fail closed. Release-all emits a zero keyboard report and framed `HALT`. `TYPE` is a real allocation-free, nonblocking TinyUSB actor: it preserves held modifiers, supports printable US-ASCII plus Enter/Tab, applies per-key, word, punctuation and thinking delays, and performs bounded typo/backspace correction. Clipboard, secret, malformed JSON, and non-ASCII payloads fail closed instead of being silently typed.

Native `KEY`, `KDOWN`, and `KUP` also map the Studio punctuation choices
comma, hyphen, period, slash, semicolon, equals, square brackets, backslash,
apostrophe, and colon to HID usages. Colon uses Shift+Semicolon on a US layout;
the Studio curly-apostrophe choice aliases the physical apostrophe key rather
than representing a Unicode character.

Human `RMOUSE` paths enforce physical pixel continuity before UART transport:
every Pico-authored `MMOVE` satisfies `dx*dx + dy*dy <= 9`. A farther Bezier
point is drained through ACK-paced Pico substeps before authored progress
advances. ARM 2.8.3 therefore remains one command to one HID report; exact
endpoints, curves, corrections and timing texture are preserved without
restoring the hidden ARM-side 1 ms subdivision.

`WATCH` carries typed descriptors. Sound descriptors contain profile ID, threshold, and sustained-duration requirements; Pico arms ARM 2.8 with framed `ASND`, continues mouse service while the ADC listener runs, consumes `EVT|ASND|DETECTED/TIMEOUT`, and feeds detections directly into `abvm_sound_detected()`. Light descriptors contain the BH1750 lux range, stable duration, and high/low-resolution mode. The native I2C0 actor on GP20/GP21 samples without sleeping, requires an uninterrupted in-range window, and resumes the exact VM lane through `abvm_light_detected()`. Missing sensors fail closed instead of skipping a guard.

The same native BH1750 actor serves read-only `LUX?` telemetry and asynchronous `LCAL|ms` calibration. Calibration accumulates min/max/average in fixed state while USB, HID, ARM UART, buttons, and the VM continue to run. Pause/Stop/route boundaries cancel active watches; ARM sound is additionally cancelled through framed `HALT`.

During a running dual-sensor Guard, two seconds of stable, uniquely matched
BH1750 readings may supervise both photocell centers. Existing photocell
centers move by at most eight ADC counts per accepted window; uncalibrated
centers initialize from its medians. Both channels update atomically, photo
tolerances remain unchanged, and a duplicate two-channel fingerprint is
rejected. If sensor 1 drifts, sensor 2 can justify a bounded correction only
when its own projection uniquely identifies a profile and both photocells
confirm it; this moves only sensor 1's derived center, by at most 0.8 Lux per
window. These learned centers stay in RAM until Guard stops, when the firmware
persists them to calibration flash.

Classroom direct-run diagnostics retain bounded compatibility commands:
`SETRES|w,h` is acknowledged as metadata because Native mouse movement is
relative, `WSND|threshold,minMs,timeoutMs` uses the same asynchronous ARM ADC
actor as ABVM, and `BEEP|hz,durationMs` uses the nonblocking GP6 PWM actor.
For ABVM Wait For Sound, the step's `threshold` is authoritative; zero opts
into the persisted physical calibration for that profile.

A typed `GUARD` constant embeds the nine calibrated optical profiles exported by Classroom Studio. The allocation-free global Guard applies unique-range classification, per-profile stability, hysteresis, sensor freshness, ordered Desktop → Login → Dashboard → Loading → Game progression, split Targeted New/Repeat Game side-states, and the dedicated DC fallback route. GP4 or `GUARD|ON` starts Guard at the physical state currently visible; `GUARD|OFF`/`HALT` stops it. Missing/ambiguous light never invents a state, sensor timeout stops execution, and every accepted transition starts the matching verified ABVM route.

Implemented: native ABP verification, millisecond scheduler, CDC control, Key/KDown/KUp/Type, bounded relative mouse, nonblocking ARM UART sound watch, nonblocking BH1750 Light Watch/calibration, global nine-profile Guard routing, HALT on every release boundary, GP3 Pause/Resume, GP4 Guard Start/Stop, independent Targeted New/Repeat and Whisper New/Repeat interrupts, nonblocking original GP6 passive-buzzer presets, and fail-closed boot/transport behavior.

Whisper New and Whisper Repeat are bounded, non-preemptible overlays. Guard
ignores all optical scene changes—including a temporary return to Desktop—until
the complete Whisper route finishes and the suspended route is restored. It
then evaluates the latest sensor state normally. The rule applies regardless of
whether the Whisper interrupt originated from light, sound, or manual control.
The sole exception is a stable Login/DC profile: disconnect recovery has
priority, cancels the transient Whisper overlay, and starts the DC route.

Targeted New and Targeted Repeat use the same bounded optical lock. Once
either light signature starts its interrupt route, Game, Desktop, Whisper,
the other Targeted signature, and unknown/ambiguous light cannot preempt it.
All Targeted steps finish before the suspended Game cursor is restored. The
sole optical exception is a stable Login/DC profile, which immediately
replaces Targeted with the disconnect-recovery route.

## Passive buzzer on GP6

The native adapter preserves physical feedback on the existing GP6 → resistor → S8050 circuit. Guard Start/Stop/Pause/Resume use the legacy multi-note patterns. Every confirmed transition after the initial state emits a distinct 150 ms profile-dependent rising sweep. Light calibration uses nine memorable 3–4 note motifs; Classroom Studio exposes a separate assignment menu so every environment can use any motif and preview it on the connected board. The selected cue IDs are stored in the Native Guard descriptor and require no PC helper at runtime. Sound calibration retains ID 1/2/3 selection, silence-start, target-start, save/error, and enter/exit feedback.

Whisper New and Whisper Repeat also carry independent board-only optical cooldowns in the Native Guard descriptor. A brief return to the same light signature during cooldown is ignored even when both global sound listeners are disabled. Classroom Studio accepts up to 3,600,000 ms (60 minutes) per optical Whisper cooldown.

After an automatic restart, a stage watchdog requires the ordered
Login/DC → Character Dashboard → Entering Game Loading → Game sequence. If the
expected stage is not seen within the configured window, Guard and the Cycle
timer are held, all input actors are released, and GP6 emits a repeating
ambulance-style siren. The board never skips a macro automatically. After the
operator fixes the scene, a manual Resume silences the alarm, preserves the
same expected stage, and re-arms the full watchdog window. Diagnostic events
include the expected profile, stage elapsed time, watchdog timeout, and Cycle
count.

When a completed Whisper interrupt restores the fishing Game cursor but the
light sensor sees Targeted instead of Game, Guard grants a special continuous
60-second grace. Route 9 is not started during this window, so the fishing loop
continues from its exact suspended cursor. A stable Game signature cancels the
grace immediately. If Targeted remains stable for the full minute, the same
operator watchdog pauses Guard/VM/Cycle, releases input, and starts the
ambulance alarm. Stable Login/DC retains immediate priority and never waits for
this grace.

Playback is allocation-free and nonblocking; no additional hardware is required.

## Autonomous shift wake (hostless)

A portable board has no clock and no host helper, yet the next shift still has
to start by itself. Two things therefore have to reach the board without a PC
running: the authored windows, and the current time.

* The authored schedule travels inside the flashed program as the same `SFT2`
  shift descriptor the round uses, so the board reads it at boot with
  `abvm_find_constant(ABVM_CONST_SHIFT)` and configures the scheduler before USB
  is even attached. Waiting for a round to reach its shift check would close a
  circle: that check belongs to the round the board was supposed to start, so a
  freshly flashed board could never arm the first window it had to wake. Boot
  reports the result as
  `EVT|WAKE|schedule|source=program|enabled=|day=|night=|lead=`, or `source=none`
  when the flashed project carries no schedule at all.
* The clock has two independent sources and needs neither at any given moment.
  The temporary Windows bridge reports the local wall clock on every shift
  identity check, and `TIME!|HH:MM` stamps it once on demand from any host tool —
  no bridge, no round, no software left running. The stamp retires the recovery
  budget exactly like an accepted bridge sample, so it is the one click that
  breaks the cold-start circle after a flash or a brownout.
* The firmware converts whichever sample it gets into a monotonic deadline
  instead of asking for a battery-backed RTC:

* `wake_scheduler_sync()` turns "the next window start is at minute X" into
  `deadline = now + (X - minute - lead)`. The nearest of the two window starts
  wins, gaps between windows are ignored, and a sample taken exactly on a start
  targets the other window.
* The deadline is recomputed on every accepted `SHIFT2!` reply, so each round
  re-synchronises the clock and clears the wake attempt counter.
* The same sample anchors the wall clock, so `wake_scheduler_wall_minute()` turns
  any later instant back into a minute of day. Every pulse log therefore carries
  both the wall time and the authored target (`wall=07:58|target=08:00`), which
  is what makes a hardware bring-up readable instead of guesswork.
* Two independent wake sources sit on the host bus, and one pulse fires both. The
  Pico is itself a HID keyboard whose descriptor advertises remote wake-up, so
  `tud_remote_wakeup()` resumes the bus directly. The Arduino board raises
  `RMWKUP` from its own suspended mouse interface, using one authored
  `MMOVE|1,0,rel,2` on the internal lane. `WAKE_USE_PICO_WAKEUP` and
  `WAKE_USE_ARM_PULSE` isolate a single path during bring-up. The Pico path is
  gated on `tud_suspend_cb(remote_wakeup_en)`, because driving resume on a bus the
  host never armed would be a protocol violation; `STATUS` reports that verdict
  as `pico-rw`.
* The Arduino board reports `EVT|HOSTUSB|UP|SUSPEND|DOWN`, so the wake is
  verified rather than assumed: the board waits for `UP`, settles for
  `WAKE_SETTLE_MS`, and only then starts the authored Startup route. If the
  host never reports `UP` the attempt is retried after `WAKE_RETRY_MS`, up to
  `WAKE_MAX_ATTEMPTS`.
* A host that is already awake skips the pulse and starts the round directly.
  That verdict comes from the bridge, though, and the bridge re-announces it
  every two seconds, so a single `UP` report can be that old. The shortcut is
  therefore taken only after the host has been reported awake for
  `WAKE_HOST_AWAKE_GRACE_MS`, so a machine that suspends right at the deadline
  still gets its pulse instead of silently losing the only wake of the window.
* Every deadline logs one
  `EVT|WAKE|due|manual=|dry=|attempts=|usb=|pico-usb=|pico-rw=` line naming the
  inputs the decision used, and `WAKE?` reports the whole deadline state on
  demand (`armed`, `manual`, `dry`, `synced`, `schedule`, `target`, `due-ms`,
  `attempts`, `phase`, `recovery`, `host`, `pico-usb`, `pico-rw`), so a wake that
  never left the board explains itself instead of looking like a dead wake path.
  Every blocker reports itself once per deadline as
  `ERR|WAKE|blocked|reason=round|recovery|calibration|state=|phase=|recovery=`,
  because a deadline that fires nothing is otherwise invisible.
* The wake path only stands down for a round that is actually driving the host
  (`ABVM_STATUS_RUNNING` or `PAUSED`). Gating it on `STOPPED` disabled the whole
  wake path after every flash, because `abvm_init()` leaves the VM in
  `ABVM_STATUS_IDLE`: the board fired no pulse and wrote no line until an
  operator pressed start/stop once.
* A bridge clock sample never cancels an operator `WAKE!` test arm while the
  authored schedule is off: there is nothing to replace it with, and disarming
  there silently cancelled the only wake of the test.
* A verified wake leaves the machine on the Windows lock screen, and the authored
  macro language has no click opcode at all (ABVM knows motion, keys and typing
  only), so nothing in the project can dismiss it. After the settle the firmware
  therefore presses `VK_RETURN` `WAKE_DISMISS_PRESSES` times, paced by
  `WAKE_DISMISS_GAP_MS`: hardware testing on the target showed that Enter alone
  drops the lock screen and signs the machine in, so the pointer is never moved
  and the round starts from the cursor position it expects. Measured on the
  target, the bridge reports `UP` about 5 s after the resume, so `WAKE_SETTLE_MS`
  is 15 s and the whole pulse-to-round sequence takes about 24 s. The step runs only
  for a host this board actually woke; `WAKE_DISMISS_ENABLED 0` removes it for a
  machine that does not lock on wake.
* The two wake sources are independent and neither is gated on the other. The
  Pico resumes the host bus from its own suspended port and needs nothing from
  the Arduino board, so an unprobed, busy or faulted board can no longer stop the
  machine from being woken — which is what used to happen, silently, because the
  pulse path returned before it reached the log. Every skip is now reported:
  `ERR|WAKE|pulse|pico-skipped|usb=|rw=` when the host never armed this board's
  own remote wake-up, `ERR|WAKE|pulse|arm-skipped|ready=|busy=` when only the
  Pico path went out, and `ERR|WAKE|pulse|wait|...` once while nothing can go out
  yet.
* The recovery path cannot park the wake machine: it is blocked on an
  unreachable board or an unreadable store only until its deadline, and then
  reports `ERR|WAKE|recovery|skipped|reason=arm|store` and lets the normal path
  run again.
* Logs survive the host being asleep. While the CDC is disconnected every line
  used to be dropped, which is exactly the window the wake decision happens in;
  the last `LOG_REPLAY_BYTES` of output are now kept in RAM and replayed, marked
  `RPL|begin` … `RPL|end`, as soon as the host is back. `CFG_TUD_CDC_TX_BUFSIZE`
  was raised so a full `STATUS` line (over 360 characters) is written in one
  piece instead of being cut at the endpoint buffer.
* The dismiss phase is bounded, because a key report is only delivered while the
  host keeps this board's own port resumed and the host can resume through the
  Arduino board instead. `WAKE_DISMISS_TIMEOUT_MS` caps the phase; on expiry the
  firmware logs `ERR|WAKE|dismiss|stall` and starts the round anyway, so a
  keyboard that cannot be delivered can never park the wake machine and cost a
  shift. While this board's own bus is still suspended the same key is also sent
  to the Arduino board (`WAKE_DISMISS_ARM_FALLBACK`,
  `WAKE_DISMISS_ARM_COMMAND`), which is the board that certainly resumed, and
  `tud_remote_wakeup()` is re-issued to ask for the port back. `STATUS` reports
  the current phase as `wake-phase`.
* `WAKE!<seconds>`, `WAKE!<seconds>!dry` and `WAKE!OFF` arm, arm-without-starting
  or clear a one-shot deadline on demand, so the path can be exercised without
  waiting for a real window. The `!dry` form wakes the host and then stops, which
  is the safe first hardware test: no authored round starts while nobody is
  watching the desktop. The next accepted clock sample replaces either form with
  the authored schedule. `TIME!|HH:MM` stamps the wall clock once and re-arms from
  the schedule the board read at boot, which is what lets a freshly flashed board
  wake its first window with no host software involved.
* A consumed test arm hands the deadline straight back to the authored windows.
  `wake_scheduler_rearm()` runs where the deadline is consumed, so one `WAKE!` run
  cannot leave the board unable to wake for the real window until some round
  happens to run another shift check — a failure that writes no line at all,
  because nothing is armed and nothing fires. A window already inside the lead
  time is deliberately left unarmed, since `wake_scheduler_sync()` falls back to
  "one minute from now" there and re-arming would become a wake loop. `WAKE!OFF`,
  an exhausted attempt budget and a failed pulse all stay disarmed on purpose.

### After a board reset

The monotonic deadline itself cannot be persisted: a reset restarts the Pico
clock and the board owns no battery-backed RTC. What is persisted in the
calibration record (version 6) is the *decision* a reset cannot undo — the host
was asleep, a wake was still owed, and how many recovery pulses were already
spent:

* On boot `wake_scheduler_recovery_needed()` decides whether the clock is really
  lost. A host that is already awake cancels the recovery.
* Otherwise the board sends one pulse that is not meant to start a round: it
  brings the host up so the bridge can hand the wall clock back. The authored
  deadline is then re-armed and the machine is free to sleep again until the real
  window. After a brownout the machine may therefore wake once, early.
* The attempt counter is persisted *before* the pulse and bounded by
  `WAKE_RECOVERY_MAX_ATTEMPTS`, so a brownout loop can never become a wake storm.
  The next accepted clock sample clears it.
* A recovery boot cannot wait for USB enumeration — a port the host suspended
  never mounts — so the mount wait is bounded by `WAKE_MOUNT_TIMEOUT_MS` and the
  recovery then runs from the normal service loop over the private UART link.
* The record is written only when the recovery decision changes, and never more
  often than `WAKE_STORE_MIN_INTERVAL_MS`, because every write erases a 4 KiB
  sector.

### When the machine is fully off

Remote wake-up only resumes a bus the host suspended, so a PC in soft-off cannot
be reached over USB by anything: neither the Pico's own resume nor the Arduino
board's `RMWKUP` has a bus to drive. The one line that still reaches it is its own
power button, which the ATX standby rail keeps alive whenever the PSU has mains.

* An optocoupler across the front-panel `PWR_BTN` header turns that button into a
  floating contact this board can close. A PC817/EL817 is enough: the button
  circuit is a pull-up with microamps through it, far inside the part's 50 mA /
  35 V output rating, and because it is an optocoupler the PC's ground never meets
  this board's.
* `POWER_BUTTON_PIN` defaults to GP7, which is free: the firmware claims GP3 and
  GP4 for the buttons, GP6 for the buzzer, GP16/GP17 for the ARM UART and
  GP20/GP21 for the light sensor's I2C0.
* Wiring: `GPIOn → 330–470 Ω → PC817 pin 1 (anode)`, `PC817 pin 2 (cathode) →
  board GND`, `PC817 pin 4 (collector) → PWR_BTN +`, `PC817 pin 3 (emitter) →
  PWR_BTN −`. If the header polarity is unknown, swap pins 3 and 4, or use two
  PC817s back to back so the contact is polarity-free.
* The press is momentary and bounded on both sides (`POWER_BUTTON_MIN_MS` 100 …
  `POWER_BUTTON_MAX_MS` 1500, default `POWER_BUTTON_MS` 300) and is always
  released from the main loop: holding the button for four seconds is a forced
  power-off.
* The board presses it only when nothing is on its own USB at all
  (`!tud_mounted()`). A host that is merely suspended keeps the port mounted and
  is woken over the bus instead, so a machine that is already running only sees a
  press if its own USB cable is out. Set Windows to ignore the power button
  ("Do nothing") before wiring this line: a stray press is then a no-op, while a
  real one still boots a machine that is off.
* A host that is still in POST looks exactly like a host that is off: until its own
  USB stack comes up, nothing of ours is on its bus either. A board that powered up
  together with the machine — the power cut that restarted both — would therefore
  read "off" a few seconds in and press a button into a running POST, and a machine
  answers that by shutting down again, undoing the very BIOS setting that brought it
  back. The press is held back for `POWER_BUTTON_GRACE_DEFAULT_MS` (60 s) instead,
  and the grace is the machine's own cold start rather than a vendor's: the longest
  time this board has watched it take to put USB up, plus
  `POWER_BUTTON_GRACE_MARGIN_MS`, clamped to `POWER_BUTTON_GRACE_MIN_MS` …
  `POWER_BUTTON_GRACE_MAX_MS` (30–150 s) and persisted in the wake record, so it
  survives the same power cut that needs it. A stored value that could not have come
  from a POST counts as nothing learned, so a migrated record can only lengthen the
  wait. `HOST_BOOT_LEARN_MIN_S` is deliberately far above this board's own
  enumeration time, because a board that restarted under a running host would
  otherwise read its own few seconds as the machine's cold start — the one sample
  that would shorten the wait into a press on a POST. `WAKE?` reports `host-boot-s=` and `pwr-grace=`, a new sample logs
  `EVT|PWRBTN|host-boot|learned-s=`, and a wait names itself once as
  `EVT|WAKE|recovery|skipped|reason=boot-grace|grace=`. Nothing here is
  vendor-specific, and the wait spends no recovery attempt: only a press does. The
  record a recovery was armed from is held for as long as that recovery is armed,
  so the wait cannot overwrite the decision it is waiting on: on a machine that is
  off there is no bus and no arm report, the live reading is always "the host is
  not asleep", and writing it back over the arming record used to cancel the owed
  press as `reason=limit` at the very end of the grace. The
  board's own LED (GP25, otherwise unused) burns steady while it runs and flashes
  bright only on a power-up or a real press, because a machine that is off has no
  console to read and an operator standing in front of it needs one signal that
  does not depend on the machine. It burns at two levels, because the two things
  worth telling apart from across the room are a board that is powered and idle
  and a board with work in hand: the idle glow is `STATUS_LED_DIM_LEVEL` (10%
  duty), found without being a beacon in the room and drawing a fraction of what a
  lit LED draws, and the working glow is `STATUS_LED_WORK_LEVEL` (50% duty), shown
  for as long as the board holds work -- a live cycle, the rest between rounds
  included, or a running or paused macro. Both levels are live settings and both
  are deliberately volatile: `LED!<0-999>` sets the idle glow and `LEDW!<0-999>`
  the working one (`0` turns the light off in either), because the right level is
  judged by eye, not in code. Two numbers here were learned the hard way. The
  idle level started at 2% and was invisible in a lit room, so an idle board read
  as an unpowered one. And the light is PWM on GP25, which the USB stack's own
  `board_init()` claims as a plain GPIO output: a setup that ran before it lit
  nothing at any level, so `status_led_init()` now runs after `board_init()` and
  `led_level()` re-makes the pin claim on every repaint. A bus
  the Arduino board reports suspended is a host that is present and asleep, so the
  press that wakes it is never delayed.
* The press spends the same persisted recovery budget as the bus pulses
  (`WAKE_RECOVERY_MAX_ATTEMPTS`), so a brownout loop cannot become a storm of
  button presses, and it names itself as
  `EVT|WAKE|recovery=power-button|attempt=|ms=|pressed=|reason=` followed by
  `EVT|PWRBTN|press` and `EVT|PWRBTN|release`. `WAKE?` reports `pwr-presses=`.
* The line can be exercised without cutting any power: `PWRBTN` presses for the
  default hold and `PWRBTN|<ms>` for an explicit one, both inside the same bounds.
  Run it with the target machine off, or with Windows set to ignore its power
  button, and read the two `EVT|PWRBTN` lines back.
* If this board is powered from the PC's own USB port, the feature needs that port
  to keep its 5 V in soft-off: leave ErP/EuP disabled and USB standby power
  enabled in the BIOS. A board that is dead while the PC is off cannot press
  anything, so a separate 5 V supply is the alternative.

## The last round of a shift

A round is not aligned to a window. Five rounds of 110–130 minutes fill a ten
hour shift, but the last one can still be fishing when the next window opens, and
then the machine does not belong on the user it is running as. Until this change
the board could only run the authored Finish at that point, and Finish sleeps the
machine — so a round that ended at 04:35 slept through the whole day shift that
had just started, and nothing woke the machine until the night window came round
again a day later.

The board now answers that question itself, before any authored step runs:

* Both halves of the answer are already on the board.
  `wake_scheduler_wall_minute()` turns the last accepted bridge sample into the
  current minute of day, and `shift_identity.selected` holds the identity the
  *current* round verified: the `SFT2` descriptor is reloaded at every shift
  check, so a value that survived into the last round was set by that round's own
  check and still describes the user the round is running as.
* `shift_kind_at_minute()` is the one window function behind both answers, so a
  board holding an anchor and a board holding a fresh bridge reply cannot
  disagree about the same minute. Start is inclusive, end is exclusive, and an
  uncovered minute owns no window.
* A turned-over window (`selected != expected`, both known) makes the board run
  the authored switch route instead of Finish, and it persists the attempt before
  that route's first step exactly as the bridge-driven switch does, so a reboot
  in the middle of the route still counts as an attempt.
* Everything else keeps the authored Finish, which is the whole point of the
  fallbacks: no flashed schedule, no wall anchor (`reason=no-clock`), an uncovered
  minute (`reason=gap`), an identity this round never verified
  (`reason=identity-unknown`), or a window that has not turned over
  (`reason=window-same`). An unanswerable question never invents a switch.
* Nothing here needs the bridge, a hotkey or a reply timeout, so the finish moment
  cannot end in a 60 s wait, an alarm, or a Pause.
* If the owed switch cannot be taken — the attempt budget is spent, or the attempt
  marker cannot be written — the board stops loudly instead of sleeping quietly
  through a shift: `ERR|CYCLE|finish|action=switch-blocked|reason=attempt-limit`
  or `reason=marker-write`, followed by the usual alarm and Pause.

The two verdicts read as:

```
EVT|CYCLE|finish|action=switch|target=day|route=16|attempt=1|minute=273|verified=night|origin=board
EVT|CYCLE|finish|action=finish|reason=window-same|minute=250
```

`minute` is the board's own wall minute at the decision (273 is 04:33), and
`verified` is the identity the round had confirmed — read before the check is
forgotten, so the line always names what the decision was taken from. `origin=board`
is what tells this decision apart from the same switch taken by a bridge-driven
shift check.

The authored switch routes are still the authored routes: they set the
destination boot user and restart the machine, and the round that follows them is
verified by the ordinary Startup shift check, which is what returns the five-round
counter to round 1. Nothing is spliced into them, and no route is run that the
operator did not write.

## A power cut, a shift, and the clock this board does not have

The board owns no battery-backed clock. It keeps time from the samples the host
hands it, so a power cut leaves it holding the schedule it was flashed with and no
wall anchor at all: no window can be armed, and the first autonomous wake of a
shift is impossible. The only source of that clock is the host software that
answers the shift handshake — and after a power cut nothing on the host runs it,
which is why an operator had to run `wake-set-clock.cmd` by hand at every outage.

There is no way for host software to run "by itself" here: something on Windows has
to launch it, and the two usual answers (a scheduled task, a Startup entry) are
exactly the resident auto-run this tooling was built to avoid. So the board asks,
with the keys the authored shift step already carries (`shift_identity.keys` plus
`hold_min`/`hold_max`): Windows launches the Nth pinned taskbar app when this board
presses Win+N, which is how the shift bridge is already launched, and that bridge
stamps the port it hears a challenge from before it sends any verdict
(`BoardNeedsClock` → `WAKE?` → `TIME!|HH:MM`). Nothing is installed, nothing stays
resident, and the tool runs, stamps and exits.

Two firmware facts were missing for that to work, and both are here:

* `SHIFT?` offers the challenge when this board has no clock and no check is in
  flight (`OK|SHIFT-CHALLENGE|<nonce>|clock=1`), so the host tool has a port to
  stamp. A check in flight still owns the answer, and a board that already has a
  clock is never offered a second one.
* A `SHIFT2!` reply that carries a stamp is accepted outside a check for the clock
  alone: no identity verdict is applied to it (the hash is read past, never
  believed), the wake deadline is re-armed from the sample exactly as a check's
  stamp does, and the acknowledgement is still sent so the tool releases the port
  instead of waiting out its own timeout. A tool that carries its own one-shot
  stamp sends `TIME!` first, so the reply that follows finds the board already
  keeping time: that stamp is left alone rather than re-synced over a real
  deadline (`OK|CLOCK|skipped|reason=synced`), and the reply is still
  acknowledged. Both shapes of tool therefore work, and neither needs an update.

The press is bounded on every side. It waits for the host to be up, settles
`CLOCK_REQUEST_SETTLE_MS` (20 s) so a desktop that is still loading is not typed at,
then retries every `CLOCK_REQUEST_RETRY_MS` (30 s) at most
`CLOCK_REQUEST_MAX_ATTEMPTS` (3) times. It never fires while a round is driving the
host, while a shift check is in flight (that check reaches the bridge by itself),
while a light or sound calibration owns both buttons, or while the recovery that
brings the host up still owns the wake. It stops on the first stamp, because
re-stamping a board that already has a clock would move a real deadline. A host that
never answers is named rather than left silent:

```
EVT|CLOCK|challenge|nonce=1f3a9c02
EVT|CLOCK|request|state=waiting|settle-ms=20000|host=UP
EVT|CLOCK|request|attempt=1|keys=2|at-s=22
OK|CLOCK|stamp|minute=1200|window=18:30|in=150|lead=2
ERR|CLOCK|no-host|attempts=3|hint=TIME!
```

The manual `TIME!|HH:MM` stamp still works exactly as before, and `WAKE?` still
reports `synced=`, so the old path is the fallback rather than the requirement.

### A session that survives the cut

The clock only gets the board back to arming windows. The other half is what it
should do with the shift it was in the middle of, and that had a hole of its own:
the persisted marker spanned the restart rather than the round, so it was clear for
the whole length of a round and a board that came back after a cut in the middle of
one resumed nothing. The marker now belongs to the session
(`calibration_store_cycle_mark_live()`: set when a round arms and again when
Startup completes, cleared by Finish, stop, failure and a confirmed switch), so a
boot that finds it has proof a round was interrupted.

That boot does not resume on the spot. Whether the shift the session belongs to is
still open is a question only a wall clock can answer, and the board has none yet,
so the session waits in `resume_pending` — deliberately outside every phase, where
it blocks nothing. That is what keeps the rest window quiet and the next window's
wake armed while the board waits for its clock.

When a clock sample arrives, the decision is the board's own and needs no bridge:
`shift_window_open()` asks the same `shift_kind_at_minute()` question the finish
decision uses, from the anchor the sample left behind and the schedule the program
carried.

* Inside a shift the session is adopted (`EVT|CYCLE|resume|decision=adopted`),
  which opens the USB/desktop gate the same way a driven restart does and replays
  the authored Startup with the round count preserved.
* In the rest window it is dropped (`EVT|CYCLE|resume|skipped|reason=rest-window`)
  and the window that is still armed starts the next shift.
* A board that lost power *inside* a shift window and has no session to adopt
  starts one (`EVT|CYCLE|start|reason=power-cut`), because the machine came up
  with nothing running and that shift is the one it must serve.

Only a clockless boot proves the cut — the RAM anchor cannot survive one — so an
ordinary board reset never starts a session by itself, the rest window never does,
and an operator stop is never undone inside the same window.

## The rest between rounds is owed to a round that finished

The authored `Startup` route opens with a settle — the rest between rounds — and
the board runs that one route in two situations: after a round ends, when it has
just driven the machine's restart, and when a session comes back from a power cut.
The settle is right for the first and pointless for the second: the machine that
came back from a cut booted on its own, and the board has already waited for it to
be up (`ARM_HOST_USB_UP`, `usb_stable_ms`, and the desktop gate or its fallback)
before it starts that route at all. A round a power cut interrupted never finished,
so it is not owed a rest.

The board can tell the two apart, so it does:

* `cycle_runtime_session_adopt()` — the power-cut path — arms the skip.
* `cycle_runtime_begin_after()` (a round that ended), `cycle_runtime_begin_shift()`
  (a switch the board drove), and `arm_run()` all clear it, so a restart this board
  drove still waits the rest out in full.
* `cycle_runtime_begin_startup()` consumes it once, so it can never outlive the
  start it belongs to.

What is left out is exactly one thing: the delay the route opens with.
`abvm_start_route_without_opening_delay()` places the lane at the route's first
instruction — nothing has run yet — inspects that instruction, and steps over it
only when it is an `ABVM_OP_DELAY`. A route that opens with an action starts
exactly where it always did, and `route.length > 1u` keeps the `END` that closes a
one-step route from being stepped over. Every authored step after the settle still
runs, so the machine is still relaunched and the shift check still runs.

The decision names itself once:

```
EVT|CYCLE|startup|settle=skipped|reason=power-cut
```

Read it beside the line that produced it. `EVT|CYCLE|start|reason=power-cut` or
`EVT|CYCLE|resume|decision=adopted` means the next `startup-start` will have no
settle in front of it. A round that finished normally shows `startup-start` with no
skip line at all, and its rest is untouched.

The macro needs no change for any of this: the settle stays authored in the route,
and only the situation decides whether it is waited out.

## Build one identity

```bash
python tools/abvm.py compile autocycle.amsj /tmp/program.abp --routes Game Whisper
export PICO_SDK_PATH=/path/to/pico-sdk
cmake -S firmware/abvm/pico -B /tmp/abvm-pico -DPICO_BOARD=pico -DABVM_PROGRAM=/tmp/program.abp -DABVM_FIRMWARE_CONFIG=/absolute/path/to/pico1-config.json
cmake --build /tmp/abvm-pico --parallel
```

## Dual BH1750 diagnostics (phase 1)

The existing sensor remains at I2C address `0x23` (`ADDR` to GND). A second BH1750 can share I2C0 on GP20/GP21 with common ground when its `ADDR` pin is tied to 3V3, selecting address `0x5C`. Both sensor VCC pins use Pico `3V3 OUT` (physical pin 36), not VBUS/5 V; GP20/SDA is physical pin 26 and GP21/SCL is physical pin 27. Keep the two address straps separate. Disconnect USB before wiring. Do not route these 3.3 V I2C signals through the Pro Micro's 5 V UART level shifter.

`LUX?` remains the original single-sensor response for compatibility. `LUX2?` is read-only diagnostic telemetry: it reports each sensor's lux and sample age, and whether the second device is ready, warming up, or missing. Classroom Studio's live light monitor prefers `LUX2?` and shows both readings; when connected to older firmware it falls back to `LUX?` and labels the second sensor unsupported.

Guard descriptors v1–v5 keep the original single-sensor classifier. Native UF2 uses a v6 paired descriptor when all nine profiles have Studio calibration, or v7 when some profiles are awaiting calibration. Both versions classify in `(M=(L1+L2)/2, D=L2-L1)` space and fail closed if either reading is missing or stale. In v7, only profiles flagged calibrated participate in matching; placeholder centers are inert until a physical calibration saves that profile. Starting Guard still requires the explicit `GUARD|ON` command; this does not enable automatic route execution.

With a v6 or v7 paired descriptor, the board's nine-position physical light-calibration mode captures both sensors together. While stopped, hold Start/Stop (GP4) for 3 seconds to enter the mode. Pause/Resume (GP3) starts a 5-second sample for the selected position; Start/Stop advances to the next position, and a 3-second Start/Stop hold exits. Each saved profile stores its measured mean/contrast center in the project-bound A/B flash record while retaining its active two-axis tolerances. A paired sample requires both sensors to be fresh and within 250 ms of each other. A measured center is saved even if its M/Δ ellipse overlaps another profile; an overlap becomes a multi-profile BH1750 candidate set at runtime rather than a calibration error. Numeric bounds and the flash transaction must still pass. Partial v7 projects can be calibrated one position at a time; unsaved positions remain unavailable to Guard. Persistent calibration records migrate through v10 without discarding the existing single-sensor, wake, shift, or cycle fields; v9 paired centers migrate with descriptor tolerances until Studio first saves explicit per-profile tolerances.

For Studio's paired import/export, the stopped board accepts `CALSYNC|DUAL|GET` and `CALSYNC|DUAL|SET|profiles=...`. Photocell-enabled v8 Guard firmware advertises `photocell=1`; GET returns each paired profile's M/Δ center and tolerance plus the captured raw ADC center, editable ADC tolerance, and whether the photocell was physically calibrated. SET accepts one or more unique profile IDs (1–9), validates numeric bounds and per-profile tolerances before writing one A/B calibration record, and leaves every unselected profile unchanged; overlapping measured M/Δ centers are retained. Both M/Δ tolerances must be at least 2 Lux and use the supported wire precision. The per-profile photocell tolerance defaults to 150 ADC counts and is editable in Classroom Studio; changing it updates the board immediately and persists it. During paired calibration the board captures a robust photocell ADC median alongside the two Lux sensors. When photocell windows overlap, adjacent ADC ranges are split at the midpoint between calibrated centers; if centers are identical, that pair remains ambiguous. At runtime the photocells only narrow a multi-profile BH1750 candidate set, require both fresh channels and calibration for every remaining candidate, and cannot override a unique BH1750 match or create a result when no BH1750 profile matches. The board does not store the raw L1/L2 sample summaries, so Studio intentionally clears those display-only values when importing a board snapshot.

`WATCH` and the direct `LCAL|ms` diagnostic remain single-sensor utilities; they do not write Guard profile centers. The paired button workflow has host-smoke coverage but still requires CI, Pico build, and hardware acceptance. With a legacy descriptor, a missing second sensor does not disable the existing single-sensor path.

CDC commands: `PING`, `STATUS`, `LUX?`, `LUX2?`, `LCAL|3000`, `GUARD|ON`, `GUARD|OFF`, `CALSTATUS`, `PAUSE`, `RESUME`, `WHISPER`, `SOUND 2`.
