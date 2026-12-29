/* Host-only test against current actor or a temporary candidate; not firmware. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "hid_keyboard.h"
#include "tusb.h"
static bool online, ready;
static unsigned fails, attempts, accepted, presses;
static char logbuf[64]; static unsigned logn;
bool tud_mounted(void){return online;}
bool tud_hid_ready(void){return ready;}
bool tud_hid_keyboard_report(uint8_t id,uint8_t mods,const uint8_t keys[6]){
    (void)id; ++attempts; if (fails) {--fails; return false;}
    assert(logn < sizeof(logbuf));
    logbuf[logn++]=(keys[0] || mods) ? 'P' : 'R';
    ++accepted; if(keys[0]||mods) ++presses; return true;
}
int abvm_constant(const AbvmVm *vm,uint16_t id,uint8_t kind,const uint8_t **p,uint32_t *size){
    (void)vm;(void)id;(void)kind;(void)p;(void)size;return 0;
}
static AbvmEvent key(void){AbvmEvent e={0};e.opcode=ABVM_OP_KEY;e.lane=1;e.operand_b='F';e.operand_c=e.operand_d=5;return e;}
static void setup(void){hid_keyboard_init();online=ready=true;fails=attempts=accepted=presses=logn=0;}
#ifdef BASELINE
static void hazard(void){
    setup();uint8_t lane=0;AbvmVm vm={0};AbvmEvent e=key();
    hid_keyboard_release_all();assert(!hid_keyboard_locked());
    assert(hid_keyboard_submit(&vm,&e,0)==HID_KEYBOARD_ACCEPTED);
    fails=1;assert(!hid_keyboard_service(0,&lane));
    assert(presses==1 && accepted==1 && logbuf[0]=='P');
}
#else
static void block_rejections(void){
    setup();uint8_t lane=0;AbvmVm vm={0};AbvmEvent e=key();uint8_t empty[6]={0};
    hid_keyboard_release_all();assert(hid_keyboard_locked());
    assert(hid_keyboard_submit(&vm,&e,0)==HID_KEYBOARD_BUSY);
    assert(hid_keyboard_submit_live("KDOWN|70",0)==HID_KEYBOARD_BUSY);
    assert(hid_keyboard_submit_trigger('F',5,5,0)==HID_KEYBOARD_BUSY);
    assert(!hid_keyboard_send_mirror_report(0,empty));
    fails=3;for(unsigned i=0;i<3;i++){assert(!hid_keyboard_service(i,&lane));assert(hid_keyboard_locked());assert(presses==0);}
    assert(hid_keyboard_submit(&vm,&e,4)==HID_KEYBOARD_BUSY);
    assert(!hid_keyboard_service(4,&lane));assert(logn==1 && logbuf[0]=='R');
    assert(!hid_keyboard_locked());assert(hid_keyboard_submit(&vm,&e,5)==HID_KEYBOARD_ACCEPTED);
    assert(!hid_keyboard_service(5,&lane));assert(logn==2 && logbuf[1]=='P');
}
static void disconnect_reconnect(void){
    setup();uint8_t lane=0;AbvmVm vm={0};AbvmEvent e=key();
    hid_keyboard_release_all();online=false;
    for(unsigned i=0;i<3;i++)assert(!hid_keyboard_service(i,&lane));
    assert(!attempts && hid_keyboard_locked());online=true;ready=false;
    assert(!hid_keyboard_service(3,&lane));assert(!attempts && hid_keyboard_locked());
    ready=true;assert(!hid_keyboard_service(4,&lane));assert(logn==1 && logbuf[0]=='R');
    assert(hid_keyboard_submit(&vm,&e,5)==HID_KEYBOARD_ACCEPTED);
    assert(!hid_keyboard_service(5,&lane));assert(logn==2 && logbuf[1]=='P');
}
static void completion_order(void){
    setup();uint8_t lane=0;AbvmVm vm={0};AbvmEvent e=key();
    assert(hid_keyboard_submit(&vm,&e,0)==HID_KEYBOARD_ACCEPTED);
    assert(!hid_keyboard_service(0,&lane));assert(logn==1 && logbuf[0]=='P');
    hid_keyboard_release_all();fails=2;
    assert(!hid_keyboard_service(1,&lane));assert(!hid_keyboard_service(2,&lane));
    assert(hid_keyboard_submit(&vm,&e,2)==HID_KEYBOARD_BUSY);
    assert(!hid_keyboard_service(3,&lane));assert(logn==2 && logbuf[1]=='R');
    assert(hid_keyboard_locked());assert(hid_keyboard_submit(&vm,&e,3)==HID_KEYBOARD_BUSY);
    assert(hid_keyboard_service(4,&lane) && lane==1);
    assert(!hid_keyboard_locked());assert(hid_keyboard_submit(&vm,&e,5)==HID_KEYBOARD_ACCEPTED);
}
static void repeat_release(void){
    setup();uint8_t lane=0;AbvmVm vm={0};AbvmEvent e=key();
    hid_keyboard_release_all();hid_keyboard_release_all();fails=1;
    assert(!hid_keyboard_service(0,&lane));assert(hid_keyboard_locked());
    assert(!hid_keyboard_service(1,&lane));assert(logn==1 && logbuf[0]=='R');
    assert(hid_keyboard_submit(&vm,&e,2)==HID_KEYBOARD_ACCEPTED);
}
#endif
int main(void){
#ifdef BASELINE
 hazard();puts("baseline ordering hazard reproduced");
#else
 block_rejections();disconnect_reconnect();completion_order();repeat_release();
 puts("candidate: 4 host fault scenarios passed");
#endif
 return 0;
}
