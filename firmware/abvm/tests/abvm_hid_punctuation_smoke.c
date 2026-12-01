#include "hid_keyboard.h"
#include "tusb.h"

#include <stdio.h>

typedef struct KeyCase {
    uint8_t vk;
    uint8_t keycode;
    uint8_t modifiers;
} KeyCase;

static const KeyCase cases[] = {
    {188u, HID_KEY_COMMA, 0u},
    {189u, HID_KEY_MINUS, 0u},
    {190u, HID_KEY_PERIOD, 0u},
    {191u, HID_KEY_SLASH, 0u},
    {186u, HID_KEY_SEMICOLON, 0u},
    {187u, HID_KEY_EQUAL, 0u},
    {219u, HID_KEY_BRACKET_LEFT, 0u},
    {221u, HID_KEY_BRACKET_RIGHT, 0u},
    {220u, HID_KEY_BACKSLASH, 0u},
    {222u, HID_KEY_APOSTROPHE, 0u},
    {0xf0u, HID_KEY_SEMICOLON, KEYBOARD_MODIFIER_LEFTSHIFT},
};

static size_t pressed_count;
static bool mismatch;

bool tud_mounted(void) { return true; }
bool tud_hid_ready(void) { return true; }
bool tud_hid_keyboard_report(uint8_t report_id, uint8_t modifiers,
                             const uint8_t keycodes[6]) {
    (void)report_id;
    bool pressed = modifiers != 0u;
    for (size_t i = 0u; i < 6u; ++i)
        if (keycodes[i]) pressed = true;
    if (!pressed) return true;

    if (pressed_count >= sizeof(cases) / sizeof(cases[0])) {
        mismatch = true;
        return true;
    }
    bool expected_key = false;
    for (size_t i = 0u; i < 6u; ++i)
        if (keycodes[i] == cases[pressed_count].keycode)
            expected_key = true;
    if (!expected_key || modifiers != cases[pressed_count].modifiers)
        mismatch = true;
    ++pressed_count;
    return true;
}

int main(void) {
    hid_keyboard_init();
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (hid_keyboard_submit_trigger(cases[i].vk, 1u, 1u, 0u) !=
            HID_KEYBOARD_ACCEPTED)
            return 1;
        for (uint32_t now = 0u; now < 5u && hid_keyboard_busy(); ++now) {
            uint8_t lane = 0u;
            (void)hid_keyboard_service(now, &lane);
        }
        if (hid_keyboard_busy()) return 2;
    }
    if (mismatch || pressed_count != sizeof(cases) / sizeof(cases[0]))
        return 3;
    puts("Pico HID punctuation and colon mapping smoke passed");
    return 0;
}