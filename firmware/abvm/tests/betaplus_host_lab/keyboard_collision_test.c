/* Host-only probe using the real keyboard actor. Not a VM, sound, or hardware test.
 * From repo root:
 * cc -std=c11 -Wall -Wextra -Werror -Ifirmware/abvm/tests/pico_stub \
 *   -Ifirmware/abvm/include -Ifirmware/abvm/pico \
 *   firmware/abvm/pico/hid_keyboard.c \
 *   firmware/abvm/tests/betaplus_host_lab/keyboard_collision_test.c \
 *   -o /tmp/betaplus-keyboard && /tmp/betaplus-keyboard
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "hid_keyboard.h"
#include "tusb.h"
static unsigned presses, releases;
bool tud_mounted(void) { return true; }
bool tud_hid_ready(void) { return true; }
bool tud_hid_keyboard_report(uint8_t id, uint8_t mods, const uint8_t keys[6]) {
    (void)id; (void)mods;
    if(keys[0]) ++presses; else ++releases;
    return true;
}
int abvm_constant(const AbvmVm *v,uint16_t id,uint8_t kind,const uint8_t **p,uint32_t *n) {
    (void)v;(void)id;(void)kind;(void)p;(void)n;return 0;
}
int main(void) {
    AbvmVm vm={0}; uint8_t lane=0;
    AbvmEvent buff={0}, catch_key={0};
    buff.opcode=catch_key.opcode=ABVM_OP_KEY;
    buff.lane=253; buff.operand_b='8'; buff.operand_c=buff.operand_d=100;
    catch_key.lane=0; catch_key.operand_b='F';catch_key.operand_c=catch_key.operand_d=20;
    hid_keyboard_init();
    assert(hid_keyboard_submit(&vm,&buff,0)==HID_KEYBOARD_ACCEPTED);
    assert(!hid_keyboard_service(0,&lane));
    assert(presses==1);
    assert(hid_keyboard_submit(&vm,&catch_key,1)==HID_KEYBOARD_BUSY);
    assert(!hid_keyboard_service(100,&lane));
    assert(hid_keyboard_service(101,&lane) && lane==253);
    assert(hid_keyboard_submit(&vm,&catch_key,102)==HID_KEYBOARD_ACCEPTED);
    assert(!hid_keyboard_service(102,&lane));
    assert(!hid_keyboard_service(122,&lane));
    assert(hid_keyboard_service(123,&lane) && lane==0);
    assert(presses==2 && releases==2);
    puts("Actual HID actor: overlap yields BUSY; retry after release succeeds.");
    return 0;
}
