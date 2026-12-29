"""Create/test a temporary host-only candidate; never changes production files."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
# In a repository checkout use the real actor; standalone fallback is for local test.
ROOT = HERE.parents[3] if HERE.name == 'betaplus_host_lab' else HERE
if HERE.name == 'betaplus_host_lab':
    ROOT = HERE.parents[3]
    actor = ROOT / 'firmware/abvm/pico/hid_keyboard.c'
    includes = [ROOT/'firmware/abvm/pico',ROOT/'firmware/abvm/include',ROOT/'firmware/abvm/tests/pico_stub']
else:
    actor = HERE / 'hid_keyboard.c'
    includes = [HERE]

def replace_once(text, old, new, count=1):
    if text.count(old) != count:
        raise SystemExit(f'actor changed; refusing experimental transformation: {old[:65]}')
    return text.replace(old, new)

def candidate(source):
    # On failed release return before the actor state machine. On success return
    # as well, so completion/new actions cannot be emitted in the same call.
    old='    if (actor.release_pending) { uint8_t empty[MAX_KEYS]={0}; if (send_report(0,empty)) actor.release_pending=false; }'
    new='    if (actor.release_pending) { uint8_t empty[MAX_KEYS]={0}; if (send_report(0,empty)) actor.release_pending=false; return false; }'
    source=replace_once(source,old,new)
    source=replace_once(source,'if (actor.phase != ACTOR_IDLE) return HID_KEYBOARD_BUSY;',
                        'if (actor.phase != ACTOR_IDLE || actor.release_pending || actor.completion_pending) return HID_KEYBOARD_BUSY;',2)
    source=replace_once(source,'if(actor.phase!=ACTOR_IDLE)return HID_KEYBOARD_BUSY;',
                        'if(actor.phase!=ACTOR_IDLE||actor.release_pending||actor.completion_pending)return HID_KEYBOARD_BUSY;')
    source=replace_once(source,'if(actor.phase!=ACTOR_IDLE||actor.persistent_modifiers)return true;',
                        'if(actor.phase!=ACTOR_IDLE||actor.release_pending||actor.completion_pending||actor.persistent_modifiers)return true;')
    source=replace_once(source,'if (!keys || actor.phase != ACTOR_IDLE || actor.release_pending) return false;',
                        'if (!keys || actor.phase != ACTOR_IDLE || actor.release_pending || actor.completion_pending) return false;')
    return '#if !defined(BETAPLUS_HOST_ONLY) || BETAPLUS_HOST_ONLY != 1\n#error "host-only experiment"\n#endif\n' + source

def build_and_run(source, binary, baseline):
    args=['cc','-std=c11','-Wall','-Wextra','-Werror','-DBETAPLUS_HOST_ONLY=1']
    if baseline: args += ['-DBASELINE=1']
    args += ['-I'+str(i) for i in includes]
    args += [str(HERE/'release_order_test.c'),str(source),'-o',str(binary)]
    subprocess.run(args,check=True);subprocess.run([str(binary)],check=True)

with tempfile.TemporaryDirectory() as d:
    temp=Path(d)
    build_and_run(actor,temp/'baseline',True)
    (temp/'candidate.c').write_text(candidate(actor.read_text()))
    build_and_run(temp/'candidate.c',temp/'candidate',False)
