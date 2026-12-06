#include "abvm_vm.h"

#include <stdio.h>
#include <stdlib.h>

static int require(int condition, const char *message) {
    if (condition) return 1;
    fprintf(stderr, "FAIL: %s\n", message);
    return 0;
}

static int first_key(AbvmVm *vm, uint16_t route, uint32_t now,
                     uint32_t expected, const char *message) {
    if (!abvm_start_route(vm, route, now)) return require(0, message);
    AbvmEvent event = abvm_tick(vm, now);
    if (event.type == ABVM_EVENT_RELEASE_ALL)
        event = abvm_tick(vm, now);
    if (event.type != ABVM_EVENT_ACTION ||
        event.opcode != ABVM_OP_KEY ||
        event.operand_b != expected) {
        fprintf(stderr, "event type=%u opcode=%u key=%lu expected=%lu route=%u flags=%04x bank=%u valid=%u\n",
                event.type,event.opcode,(unsigned long)event.operand_b,
                (unsigned long)expected,vm->route_id,vm->route_flags,
                vm->active_macro_bank,vm->macro_bank_valid);
        return require(0, message);
    }
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 2) return require(0, "program path");
    FILE *file = fopen(argv[1], "rb");
    if (!file) return require(0, "open program");
    if (fseek(file, 0, SEEK_END) != 0) return require(0, "seek");
    long length = ftell(file);
    if (length <= 0 || fseek(file, 0, SEEK_SET) != 0)
        return require(0, "program length");
    uint8_t *image = (uint8_t *)malloc((size_t)length);
    if (!image || fread(image, 1, (size_t)length, file) != (size_t)length)
        return require(0, "read program");
    fclose(file);

    AbvmVm vm;
    if (!require(abvm_init(&vm, image, (size_t)length), "verify program") ||
        !require(abvm_has_macro_banks(&vm), "detect both banks") ||
        !require(!abvm_start_route(&vm, 8u, 0u),
                 "unknown selector must not default to Day") ||
        !require(first_key(&vm, 3u, 1u, 67u,
                           "shared Startup is available before selector"),
                 "shared Startup"))
        return 1;

    abvm_set_macro_bank(&vm, ABVM_MACRO_BANK_DAY);
    if (!require(first_key(&vm, 8u, 2u, 65u, "Day Game route"),
                 "Day route selection"))
        return 1;
    /* Changing the physical selector during a running route only affects the
     * next top-level route; an interrupt stays in the active route's bank. */
    abvm_set_macro_bank(&vm, ABVM_MACRO_BANK_NIGHT);
    AbvmEvent interrupt;
    if (!require(abvm_interrupt_route(&vm, 10u, 3u),
                 "start Day-bank Whisper interrupt"))
        return 1;
    interrupt = abvm_tick(&vm, 3u);
    if (interrupt.type == ABVM_EVENT_RELEASE_ALL)
        interrupt = abvm_tick(&vm, 3u);
    if (!require(interrupt.type == ABVM_EVENT_ACTION &&
                 interrupt.opcode == ABVM_OP_KEY &&
                 interrupt.operand_b == 68u,
                 "interrupt preserves the active Day bank"))
        return 1;
    abvm_stop(&vm, 4u);
    abvm_set_macro_bank(&vm, ABVM_MACRO_BANK_NIGHT);
    if (!require(first_key(&vm, 8u, 5u, 66u, "Night Game route"),
                 "Night route selection"))
        return 1;

    puts("macro-bank runtime: selector required; shared route; frozen interrupt bank; Day/Night dispatch passed");
    free(image);
    return 0;
}