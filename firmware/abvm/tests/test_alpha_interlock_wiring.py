"""Static wiring contracts; do not replace board or end-to-end testing."""
import pathlib, unittest
P=pathlib.Path(__file__).resolve().parents[1]/'pico'
M=(P/'main.c').read_text()
G=(P/'guard_runtime.c').read_text()
B=(P/'buzzer.c').read_text()
class Wiring(unittest.TestCase):
 def test_boot_is_locked_only_in_alpha_and_serial_does_not_unlock(self):
  self.assertIn('sensor_interlock_latched = ABVM_ALPHA_MODE != 0',M)
  self.assertIn('if(sensor_interlock_latched&&!manual)',M)
  self.assertIn('start_control(now,false);',M[M.index('else if (!strcmp(line, "START")'):])
  self.assertIn('if(blue==BUTTON_SHORT)start_control(now,true)',M)
 def test_automatic_paths_are_gated(self):
  for name in ('cycle','boot_resume','wake','vm','shift_check','game_buffs','ambient_mouse','global_sound_listener','pending_sound_whisper'):
   start=M.index('static void service_'+name+'(uint32_t now) {')
   if name=='wake':
    self.assertIn('if(sensor_interlock_latched) {\n        service_wake_interlocked(now);\n        return;',M[start:start+220],name)
   else:
    self.assertIn('if(sensor_interlock_latched)return;',M[start:start+180],name)
  wake=M[M.index('static void service_wake_interlocked(uint32_t now) {'):M.index('\nstatic void service_wake(uint32_t now) {')]
  self.assertIn('wake_pulse_arm(now)',wake)
  self.assertNotIn('hid_keyboard_submit',wake)
  self.assertNotIn('power_button_press',wake)
  self.assertNotIn('start_control(',wake)
  self.assertIn('!sensor_interlock_latched&&wake_scheduler.enabled',M)
 def test_trip_is_soft_stop_and_manual_controls_remain_available(self):
  start=M.index('if(guard_event.type==GUARD_EVENT_SENSOR_INTERLOCK)')
  event=M[start:M.index('} else if(guard_event.type==GUARD_EVENT_WATCHDOG_TRIPPED)',start)]
  for x in ('sensor_interlock_latched=true','release_all_actors(now)','cycle_runtime_manual_stop()','buzzer_sensor_alarm_start(now)','control=available','recalibration=not-required'):
   self.assertIn(x,event)
  self.assertNotIn('calibration_store_recal_required_mark(',event)
  start=M.index('static void start_control(uint32_t now,bool manual) {')
  body=M[start:M.index('\nstatic void stop_control',start)]
  self.assertIn('if(sensor_interlock_latched&&!manual)',body)
  self.assertIn('RECALIBRATION-ADVISORY|start=allowed',body)
  self.assertNotIn('start=recalibrate-position',body)
  stop=M[M.index('static void stop_control(uint32_t now) {'):M.index('static void toggle_pause',M.index('static void stop_control(uint32_t now) {'))]
  self.assertIn('buzzer_sensor_alarm_stop()',stop)
  self.assertIn('if(sensor_alarm){begin(sensor_interlock_cycle',B)
 def test_restart_window_suspends_guard_until_startup_finishes(self):
  start=M.index('static void service_light(uint32_t now) {')
  end=M.index('static void ',start+20)
  body=M[start:end]
  self.assertIn('light_sensor_service(&vm, now)',body)
  self.assertIn('!cycle_runtime_restart_critical()',body)
  self.assertIn('guard_runtime_service(&vm, now)',body)
 def test_persistent_profile_recalibration_is_advisory(self):
  C=(P/'calibration_runtime.c').read_text()
  save=C[C.index('static bool save_alpha_independent_light('):
         C.index('\nstatic void persist_pending_photocells',C.index('static bool save_alpha_independent_light('))]
  self.assertIn('calibration_store_recal_required_clear(cal.profile)',save)
  STORE=(P/'calibration_store.c').read_text()
  self.assertIn('recalibration_state_valid_or_absent(record)',STORE)
  self.assertIn('ALPHA_RECAL_STATE_OFFSET',STORE)
 def test_direct_host_outputs_cannot_bypass_alpha_interlock(self):
  direct=M[M.index('else if (!strncmp(line, "MMOVE|", 6) ||'):
           M.index('else if (!strncmp(line, "WSND|", 5)) {')]
  pwr=M[M.index('else if (!strncmp(line, "PWRBTN", 6))'):
        M.index('else if (!strncmp(line, "LED!", 4))')]
  self.assertEqual(direct.count('alpha_first_output_allowed(now)'),2)
  self.assertEqual(direct.count('alpha_first_output_accepted()'),2)
  self.assertIn('alpha_first_output_allowed(now)',pwr)
  self.assertIn('alpha_first_output_accepted()',pwr)
 def test_monitor_precedes_running_check(self):
  start=G.index('void guard_runtime_service(AbvmVm *vm, uint32_t now) {')
  end=G.index('if (!guard.running || guard.paused)',start)
  body=G[start:end+len('if (!guard.running || guard.paused)')]
  self.assertLess(body.index('alpha_sensor_interlock(vm,now)'),body.index('if (!guard.running || guard.paused)'))
if __name__=='__main__':unittest.main()

