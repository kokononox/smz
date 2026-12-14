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
   self.assertIn('if(sensor_interlock_latched)return;',M[start:start+180],name)
  self.assertIn('!sensor_interlock_latched&&wake_scheduler.enabled',M)
 def test_trip_releases_and_alarms(self):
  start=M.index('if(guard_event.type==GUARD_EVENT_SENSOR_INTERLOCK)')
  event=M[start:M.index('} else if(guard_event.type==GUARD_EVENT_WATCHDOG_TRIPPED)',start)]
  for x in ('sensor_interlock_latched=true','release_all_actors(now)','cycle_runtime_manual_stop()','buzzer_sensor_alarm_start(now)'):
   self.assertIn(x,event)
  self.assertIn('if(sensor_alarm){begin(sensor_interlock_cycle',B)
 def test_monitor_precedes_running_check(self):
  start=G.index('void guard_runtime_service(AbvmVm *vm, uint32_t now) {')
  end=G.index('if (!guard.running || guard.paused)',start)
  body=G[start:end+len('if (!guard.running || guard.paused)')]
  self.assertLess(body.index('alpha_sensor_interlock(vm,now)'),body.index('if (!guard.running || guard.paused)'))
if __name__=='__main__':unittest.main()
