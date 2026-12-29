/* Actual VM/keyboard + isolated queue: never compiled into production. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abvm_vm.h"
#include "deferred_key_lab.h"
#include "hid_keyboard.h"
#include "tusb.h"
static bool online = true;
static unsigned fail_next_report;
static unsigned cast_keys, buff_keys, catch_keys;
bool tud_mounted(void) { return online; }
bool tud_hid_ready(void) { return online; }
bool tud_hid_keyboard_report(uint8_t id, uint8_t mods, const uint8_t keys[6]) {
    (void)id; (void)mods; assert(online);
    if (fail_next_report) { --fail_next_report; return false; }
    if (keys[0] == HID_KEY_7) ++cast_keys;
    else if (keys[0] == HID_KEY_8) ++buff_keys;
    else if (keys[0] == HID_KEY_A + ('F' - 'A')) ++catch_keys;
    else assert(keys[0] == 0);
    return true;
}
static uint8_t *image; static size_t image_size;
static void finish_or_release(AbvmVm *vm, uint32_t now) {
    uint8_t lane;
    if (hid_keyboard_service(now, &lane)) {
        if (lane != 253u) assert(abvm_complete_action(vm, lane, now));
    }
}
static void set_up(AbvmVm *vm, DeferredKeyLab *q) {
    memset(vm, 0, sizeof(*vm)); memset(q, 0, sizeof(*q));
    online=true;cast_keys=buff_keys=catch_keys=0;hid_keyboard_init();
    assert(abvm_init(vm, image, image_size)); assert(abvm_start_route(vm,8,0));
    bool watched=false;
    for (uint32_t now=0; now<100; ++now) {
        finish_or_release(vm,now);
        AbvmEvent e=abvm_tick(vm,now);
        assert(e.type != ABVM_EVENT_FAULT);
        if (e.type==ABVM_EVENT_RELEASE_ALL) hid_keyboard_release_all();
        else if (e.type==ABVM_EVENT_ACTION) {
            if (e.opcode==ABVM_OP_BUFF) assert(abvm_complete_action(vm,e.lane,now));
            else if (watched) {
                assert(e.opcode==ABVM_OP_KEY && e.operand_b=='F');
                assert(hid_keyboard_submit(vm,&e,now)==HID_KEYBOARD_BUSY);
                assert(defer_key_capture(q,vm,&e));
                assert(!defer_key_capture(q,vm,&e));
                return;
            } else assert(hid_keyboard_submit(vm,&e,now)==HID_KEYBOARD_ACCEPTED);
        } else if (e.type==ABVM_EVENT_WATCH_ARMED) {
            assert(cast_keys==1); watched=true;
            AbvmEvent key={0}; key.opcode=ABVM_OP_KEY;key.lane=253;
            key.flags=1;key.operand_b='8';key.operand_c=key.operand_d=100;
            assert(hid_keyboard_submit(vm,&key,now)==HID_KEYBOARD_ACCEPTED);
            assert(abvm_sound_detected(vm,2,now));
        }
    }
    assert(!"failed to reach blocked sound response");
}
static void release_pending(AbvmVm *vm, uint32_t now) {
    AbvmEvent e=abvm_tick(vm,now);assert(e.type==ABVM_EVENT_RELEASE_ALL);
    hid_keyboard_release_all();hid_keyboard_discard_completion();
    finish_or_release(vm,now);
}
static void send_once(AbvmVm *vm, DeferredKeyLab *q, uint32_t now) {
    assert(defer_key_poll(q,vm,true,hid_keyboard_locked(),true)==DEFER_READY);
    assert(hid_keyboard_submit(vm,&q->event,now)==HID_KEYBOARD_ACCEPTED);
    defer_key_accepted(q);assert(defer_key_poll(q,vm,true,false,true)==DEFER_EMPTY);
    for (uint32_t t=now;t<now+30;t++) finish_or_release(vm,t);
    assert(catch_keys==1);
}
static void test_pause(void) {
    AbvmVm vm; DeferredKeyLab q;set_up(&vm,&q);
    assert(defer_key_poll(&q,&vm,true,true,true)==DEFER_WAIT);
    assert(abvm_pause(&vm,101));
    assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_WAIT);
    release_pending(&vm,102);
    assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_WAIT && catch_keys==0);
    assert(abvm_resume(&vm,300));send_once(&vm,&q,301);
}
static void test_stop(void) {
    AbvmVm vm; DeferredKeyLab q;set_up(&vm,&q);
    abvm_stop(&vm,101);
    assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_STALE && catch_keys==0);
    release_pending(&vm,102);assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_EMPTY);
}
static void test_restart(void) {
    AbvmVm vm; DeferredKeyLab q;set_up(&vm,&q);
    assert(abvm_start_route(&vm,8,101));
    assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_STALE && catch_keys==0);
}
static void test_interrupt_resume(void) {
    AbvmVm vm; DeferredKeyLab q;set_up(&vm,&q);
    assert(abvm_interrupt_route(&vm,10,101));
    assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_WAIT);
    release_pending(&vm,102);
    bool resumed=false;
    for (uint32_t now=103;now<200;now++) {
        assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_WAIT);
        AbvmEvent e=abvm_tick(&vm,now);
        assert(e.type != ABVM_EVENT_ACTION && e.type != ABVM_EVENT_FAULT);
        if(e.type==ABVM_EVENT_INTERRUPT_RESUME){resumed=true;break;}
    }
    assert(resumed);send_once(&vm,&q,201);
}
static void test_offline_and_stale_lane(void) {
    AbvmVm vm;DeferredKeyLab q;set_up(&vm,&q);
    hid_keyboard_release_all();hid_keyboard_discard_completion();
    finish_or_release(&vm,101);
    online=false;
    assert(defer_key_poll(&q,&vm,false,false,true)==DEFER_WAIT && catch_keys==0);
    online=true;
    assert(defer_key_poll(&q,&vm,true,false,false)==DEFER_WAIT);
    send_once(&vm,&q,200);
    set_up(&vm,&q);vm.lanes[q.event.lane].pc++;
    assert(defer_key_poll(&q,&vm,true,false,true)==DEFER_STALE);
}
/* Document a real actor limitation: it can accept a key while RELEASE_ALL is
 * still pending; if the first report is rejected, the press may be sent in the
 * same service call. This probe is intentionally NOT a fix. */
static void test_release_order_hazard(void) {
    AbvmVm vm={0}; uint8_t lane=0; online=true;catch_keys=0;hid_keyboard_init();
    hid_keyboard_release_all();
    assert(!hid_keyboard_locked()); /* Does not include release_pending. */
    AbvmEvent e={0};e.opcode=ABVM_OP_KEY;e.lane=0;e.flags=1;
    e.operand_b='F';e.operand_c=e.operand_d=10;
    assert(hid_keyboard_submit(&vm,&e,0)==HID_KEYBOARD_ACCEPTED);
    fail_next_report=1; /* Reject release, accept subsequent press. */
    assert(!hid_keyboard_service(0,&lane));
    assert(catch_keys==1);
    hid_keyboard_init();
}
int main(int argc,char **argv) {
    assert(argc==2); FILE *f=fopen(argv[1],"rb");assert(f);
    assert(!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>0);rewind(f);
    image_size=(size_t)n;image=malloc(image_size);assert(image);
    assert(fread(image,1,image_size,f)==image_size);fclose(f);
    test_pause();test_stop();test_restart();test_interrupt_resume();test_offline_and_stale_lane();test_release_order_hazard();
    free(image);puts("host queue lifecycle passed; existing release-order hazard reproduced");return 0;
}
