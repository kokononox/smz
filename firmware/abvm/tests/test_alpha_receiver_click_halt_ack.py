"""WIP: exercise the actual receiver click-hold handler with mock channels."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / 'firmware/arm28/ams_board26_impl.h'

class ClickHaltAck(unittest.TestCase):
    def test_receiver_handler(self):
        source = SOURCE.read_text()
        start = source.index('static bool wait_mouse_hold_or_abort(uint16_t holdMs) {')
        end = source.index('// ================= command handler', start)
        handler = source[start:end]
        harness = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using std::string; using std::vector;
struct Stream {};
struct Port : Stream { bool available() const { return ready; } bool ready = false; };
Port Serial, Serial1;
Stream* g_out = nullptr;
static char g_line1[128], g_line[128];
#define MAX_PT 128
static unsigned ticks, halts;
static vector<string> events;
unsigned long millis() { return ticks; }
void delay(unsigned n) { ticks += n; }
void do_halt() { ++halts; }
void send_line(const char* s) { events.push_back(string(g_out ? "brain:" : "usb:") + s); }
void reply_ok(const char* s) { string v = string("OK|") + s; send_line(v.c_str()); }
void reply_err(const char* s) { string v = string("ERR|") + s; send_line(v.c_str()); }
bool serial1_line_ready() { if (!Serial1.ready) return false; Serial1.ready=false; strcpy(g_line1,"HALT"); return true; }
bool read_line_blocking(int) { Serial.ready=false; strcpy(g_line,"wire"); return true; }
bool decrypt_to(const char*, char* out, uint8_t) { strcpy(out,"HALT"); return true; }
''' + handler + r'''
void scenario(bool click_brain, bool halt_brain) {
  ticks=halts=0; events.clear(); Serial.ready=!halt_brain; Serial1.ready=halt_brain;
  g_out = click_brain ? static_cast<Stream*>(&Serial1) : nullptr;
  Stream* original = g_out;
  assert(!wait_mouse_hold_or_abort(10));
  assert(halts==1 && g_out==original && events.size()==2);
  assert(events[0] == string(click_brain ? "brain:" : "usb:")+"ERR|ABORTED|MCLICK");
  assert(events[1] == string(halt_brain ? "brain:" : "usb:")+"OK|HALT");
}
int main() {
  scenario(true,true); scenario(false,true); scenario(true,false); scenario(false,false);
  ticks=halts=0; events.clear(); Serial.ready=Serial1.ready=false; g_out=nullptr;
  assert(wait_mouse_hold_or_abort(10)); assert(!halts && events.empty());
  puts("PASS 4 channel combinations and uninterrupted click hold");
}
'''
        with tempfile.TemporaryDirectory() as d:
            cpp = Path(d) / 'test.cpp'; exe = Path(d) / 'test'
            cpp.write_text(harness)
            subprocess.run(['c++', '-std=c++11', '-Wall', '-Wextra', '-Werror', str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

if __name__ == '__main__': unittest.main()
