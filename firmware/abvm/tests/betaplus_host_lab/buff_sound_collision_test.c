/* HOST EXPERIMENT ONLY. Forces a buff during an active sound watch to expose
 * the present keyboard collision. It does NOT exercise the production adapter,
 * nor provide a production retry queue or validate stop/pause/optical safety. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "abvm_vm.h"
#include "game_buff_runtime.h"
#include "hid_keyboard.h"
#include "tusb.h"

static unsigned buff_presses, cast_presses, catch_presses;
bool tud_mounted(void) { return true; }
bool tud_hid_ready(void) { return true; }
bool tud_hid_keyboard_report(uint8_t id, uint8_t mods, const uint8_t keys[6]) {
    (void)id; (void)mods;
    if (keys[0] == HID_KEY_8) ++buff_presses;
    else if (keys[0] == HID_KEY_7) ++cast_presses;
    else if (keys[0] == HID_KEY_A + ('F' - 'A')) ++catch_presses;
    else assert(keys[0] == 0);
    return true;
}
int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb"); assert(f);
    assert(!fseek(f, 0, SEEK_END)); long size = ftell(f); assert(size > 0);
    rewind(f); uint8_t *image = malloc((size_t)size); assert(image);
    assert(fread(image, 1, (size_t)size, f) == (size_t)size); fclose(f);
    AbvmVm vm = {0}; assert(abvm_init(&vm, image, (size_t)size));
    hid_keyboard_init(); assert(abvm_start_route(&vm, 8u, 0u));
    GameBuffConfig c = {0}; c.enabled = true; c.key_count = 1; c.keys[0] = '8';
    c.interval_min_ms = c.interval_max_ms = 1000;
    c.hold_min_ms = c.hold_max_ms = 100;
    GameBuffRuntime buff; assert(game_buff_init(&buff, &c, 1u, 7u));
    game_buff_new_game(&buff);
    bool watched = false, blocked = false, completed_buff = false;
    bool have_response = false, retried = false;
    AbvmEvent response = {0};
    for (uint32_t now = 0; now < 500; ++now) {
        uint8_t lane = 0;
        if (hid_keyboard_service(now, &lane)) {
            if (lane == 253u) {
                assert(game_buff_key_finished(&buff, now)); completed_buff = true;
            } else assert(abvm_complete_action(&vm, lane, now));
        }
        if (have_response && completed_buff && !retried) {
            assert(hid_keyboard_submit(&vm, &response, now) == HID_KEYBOARD_ACCEPTED);
            retried = true;
        }
        if (retried && catch_presses == 1 && !hid_keyboard_locked()) break;
        AbvmEvent e = abvm_tick(&vm, now);
        assert(e.type != ABVM_EVENT_FAULT);
        if (e.type == ABVM_EVENT_ACTION) {
            if (e.opcode == ABVM_OP_BUFF) {
                /* Skip checkpoint to arrange the overlap in this test only. */
                assert(abvm_complete_action(&vm, e.lane, now));
            } else if (watched) {
                assert(!have_response && e.opcode == ABVM_OP_KEY);
                assert(hid_keyboard_submit(&vm, &e, now) == HID_KEYBOARD_BUSY);
                response = e; have_response = blocked = true;
            } else assert(hid_keyboard_submit(&vm, &e, now) == HID_KEYBOARD_ACCEPTED);
        } else if (e.type == ABVM_EVENT_WATCH_ARMED) {
            assert(!watched); watched = true;
            /* This gate forces a hypothetical future overlap, NOT production behavior. */
            GameBuffGate gate = {true, false, false, true, true};
            GameBuffEvent b = game_buff_service(&buff, now, gate);
            assert(b.kind == GAME_BUFF_EVENT_KEY_REQUEST && b.hold_ms == 100);
            AbvmEvent key = {0}; key.opcode = ABVM_OP_KEY; key.lane = 253u;
            key.flags = 1; key.operand_b = '8'; key.operand_c = key.operand_d = b.hold_ms;
            assert(hid_keyboard_submit(&vm, &key, now) == HID_KEYBOARD_ACCEPTED);
            assert(game_buff_key_accepted(&buff));
            assert(abvm_sound_detected(&vm, 2u, now));
        }
    }
    assert(watched && blocked && completed_buff && retried);
    assert(buff_presses == 1 && cast_presses == 1 && catch_presses == 1);
    assert(vm.status == ABVM_STATUS_RUNNING);
    free(image);
    puts("host-only forced overlap: BUSY observed; test-managed retry sends one response");
    return 0;
}
