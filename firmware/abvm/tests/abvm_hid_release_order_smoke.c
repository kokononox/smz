#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "abvm_vm.h"
#include "hid_keyboard.h"
#include "tusb.h"

static struct { uint8_t modifiers, keys[6]; } reports[8];
static unsigned report_count, report_attempts, rejected_reports;

bool tud_mounted(void) { return true; }
bool tud_hid_ready(void) { return true; }
bool tud_hid_keyboard_report(uint8_t report_id, uint8_t modifiers,
                             const uint8_t keycodes[6]) {
    (void)report_id;
    ++report_attempts;
    if (rejected_reports) {
        --rejected_reports;
        return false;
    }
    if (report_count >= sizeof(reports) / sizeof(reports[0])) return false;
    reports[report_count].modifiers = modifiers;
    memcpy(reports[report_count].keys, keycodes, sizeof(reports[report_count].keys));
    ++report_count;
    return true;
}
int abvm_constant(const AbvmVm *vm, uint16_t constant_id, uint8_t kind,
                  const uint8_t **payload, uint32_t *size) {
    (void)vm; (void)constant_id; (void)kind; (void)payload; (void)size;
    return 0;
}

static bool report_is_empty(const unsigned index) {
    if (reports[index].modifiers) return false;
    for (unsigned i = 0; i < sizeof(reports[index].keys); ++i)
        if (reports[index].keys[i]) return false;
    return true;
}

int main(void) {
    uint8_t completed_lane = 0u;
    AbvmVm vm = {0};
    AbvmEvent key = {0};
    const uint8_t empty_keys[6] = {0};

    hid_keyboard_init();
    if (hid_keyboard_submit_trigger('A', 10u, 10u, 0u) != HID_KEYBOARD_ACCEPTED)
        return 1;
    if (hid_keyboard_service(0u, &completed_lane)) return 2;
    if (report_count != 1u || reports[0].keys[0] != HID_KEY_A) return 3;

    /* Interrupt the held key. A failed neutral report must keep every lane closed. */
    hid_keyboard_release_all();
    rejected_reports = 2u;
    if (hid_keyboard_service(1u, &completed_lane)) return 4;
    if (hid_keyboard_service(2u, &completed_lane)) return 5;
    if (report_count != 1u || report_attempts != 3u) return 6;
    if (!hid_keyboard_busy() || !hid_keyboard_locked()) return 7;
    if (hid_keyboard_submit_trigger('B', 10u, 10u, 2u) != HID_KEYBOARD_BUSY)
        return 8;
    key.opcode = ABVM_OP_KEY;
    key.lane = 1u;
    key.flags = 1u;
    key.operand_b = 'B';
    if (hid_keyboard_submit(&vm, &key, 2u) != HID_KEYBOARD_BUSY) return 9;
    if (hid_keyboard_submit_live("KDOWN|67", 2u) != HID_KEYBOARD_BUSY) return 10;
    if (hid_keyboard_send_mirror_report(0u, empty_keys)) return 11;

    /* Accept the release, then allow a fresh press; the accepted report order matters. */
    if (!hid_keyboard_service(3u, &completed_lane)) return 12;
    if (report_count != 2u || !report_is_empty(1u)) return 13;
    if (hid_keyboard_busy() || hid_keyboard_locked()) return 14;
    if (hid_keyboard_submit_trigger('B', 10u, 10u, 4u) != HID_KEYBOARD_ACCEPTED)
        return 15;
    if (hid_keyboard_service(4u, &completed_lane)) return 16;
    if (report_count != 3u || reports[2].keys[0] != HID_KEY_A + 1u) return 17;

    printf("PASS: USB release retry blocks VM, trigger, live, and mirror input until accepted (%u reports)\n",
           report_count);
    return 0;
}
