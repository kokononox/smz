"""HOST-ONLY UART parser thought experiment. NOT production firmware.
The marker records a modeled stop only; it does not call do_halt or send USB HID.
"""
from pathlib import Path
import subprocess
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[3]
s=(ROOT / 'firmware/arm28/ams_board26_impl.h').read_text();start=s.index('static bool frame_unwrap(char* line)');end=s.index('// ================= sound (A0)',start); parser=s[start:end]
old="    char c = (char)Serial1.read();\n    if (c == '\\r') continue;"
new="""    char c = (char)Serial1.read();
    // HOST-ONLY prototype: reserved CAN byte latches a receiver stop.
    if ((unsigned char)c == 0x18) { g_line1Len=0; stop_latched=true; stop_events++; continue; }
    if (c == '\\r') continue;"""
assert parser.count(old)==1; parser=parser.replace(old,new)
old2='      return true;\n    }\n    if (g_line1Len < MAX_PT - 1)'
new2='      if (stop_latched && strcmp(g_line1, "HALT") != 0) { blocked++; continue; }\n      return true;\n    }\n    if (g_line1Len < MAX_PT - 1)'
assert parser.count(old2)==1;parser=parser.replace(old2,new2)
head=r'''#include <cstdint>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace std;
#define MAX_PT 96
static char g_line1[MAX_PT]; static unsigned char g_line1Len=0; static bool g_framedLink=false;
static bool stop_latched=false;static int stop_events=0,blocked=0,errors=0;
struct Fake{string bytes;size_t idx=0;bool available(){return idx<bytes.size();}int read(){return bytes[idx++];}}Serial1;
static Fake* g_out=nullptr;void reply_err(const char*){errors++;}
'''
test=r'''
static string frame(string p){unsigned s=0;for(unsigned char c:p)s=(s+c)&255;char h[5];snprintf(h,sizeof h,"#%02X|",s);return string(h)+p+"\n";}
struct Result{int moves=0,halts=0,stops=0,blocked=0,errors=0;};
Result run(string wire){g_line1Len=0;g_framedLink=true;stop_latched=false;stop_events=blocked=errors=0;Serial1.bytes=wire;Serial1.idx=0;Result r;while(serial1_line_ready()){if(!strncmp(g_line1,"MMOVE|",6))r.moves++;else if(!strcmp(g_line1,"HALT"))r.halts++;}r.stops=stop_events;r.blocked=blocked;r.errors=errors;return r;}
int main(){string move=frame("MMOVE|1,0,rel,2"),halt=frame("HALT"),can(1,'\x18');
for(size_t i=0;i<move.size();++i){auto r=run(move.substr(0,i)+can+"\n"+halt);assert(r.moves==0&&r.stops==1&&r.halts==1);}
auto stale=run(can+move+halt);assert(stale.moves==0&&stale.blocked==1&&stale.halts==1);
auto fifo=run(move+can+halt);assert(fifo.moves==1&&fifo.stops==1&&fifo.halts==1);
auto dropped=run(move.substr(0,1)+halt);assert(dropped.stops==0&&dropped.halts==0);
auto legacy=run(move+halt);assert(legacy.moves==1&&legacy.halts==1);
auto duplicate=run(move+move+can+halt);assert(duplicate.moves==2&&duplicate.stops==1);
printf("PASS %zu partial-prefix cases: stop byte then delimiter and HALT, no move parsed\n",move.size());
printf("PASS stop latch blocks a complete later move; legacy behavior unchanged absent stop\n");
printf("LIMIT already-complete frame before stop: %d move executed; stop arrives afterward\n",fifo.moves);
printf("LIMIT repeated move before stop: %d executions (ACK loss/retry model)\n",duplicate.moves);
printf("LIMIT lost stop byte: stop events=%d HALT accepted=%d\n",dropped.stops,dropped.halts);
}
'''
class ReceiverStopMarkerLab(unittest.TestCase):
    def test_parser_marker_characterization(self):
        with tempfile.TemporaryDirectory() as td:
            cpp = Path(td) / "receiver_stop_lab.cpp"
            exe = Path(td) / "receiver_stop_lab"
            cpp.write_text(head + parser + test)
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-O2', str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

if __name__ == '__main__':
    unittest.main()
