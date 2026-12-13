/* Host-only: execute the real calibration_store.c against a byte-step flash
 * model. Byte-step interruption is a model, not a claim about RP2040 flash. */
#include <assert.h>
#include <setjmp.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "calibration_store.c"

uint8_t *test_flash;
static jmp_buf reset_jump;
static long cut_at = -1, step;
static bool inject_corruption;
uint32_t save_and_disable_interrupts(void) { return 0; }
void restore_interrupts(uint32_t irq) { (void)irq; }
static void maybe_cut(void) { if (cut_at >= 0 && step++ == cut_at) longjmp(reset_jump, 1); }
void flash_range_erase(uint32_t offset, size_t size) {
    assert(offset % FLASH_SECTOR_SIZE == 0 && size == FLASH_SECTOR_SIZE);
    for (size_t i = 0; i < size; ++i) { maybe_cut(); test_flash[offset+i] = 0xff; }
}
void flash_range_program(uint32_t offset, const uint8_t *src, size_t size) {
    assert(offset % FLASH_PAGE_SIZE == 0 && size % FLASH_PAGE_SIZE == 0);
    for (size_t i = 0; i < size; ++i) { maybe_cut(); test_flash[offset+i] &= src[i]; }
    if (inject_corruption && offset % FLASH_SECTOR_SIZE == ALPHA_EXT_OFFSET) test_flash[offset] &= 0xfeu;
}
static void put(uint32_t a, uint32_t b) {
    uint32_t c1[9] = {a, 300}, c2[9] = {b, 400};
    uint32_t t1[9] = {20, 30}, t2[9] = {25, 35};
    assert(calibration_store_independent_sync(3, 3, c1, t1, c2, t2));
}
static void verify(uint32_t a, uint32_t b) {
    uint32_t x, y;
    assert(calibration_store_independent_get(1, false, &x, &y) && x == a && y == 20);
    assert(calibration_store_independent_get(1, true, &x, &y) && x == b && y == 25);
    assert(calibration_store_independent_get(2, false, &x, &y) && x == 300 && y == 30);
    assert(calibration_store_independent_get(2, true, &x, &y) && x == 400 && y == 35);
    uint32_t low, high;
    assert(calibration_store_light_get(1, &low, &high) && low == 81 && high == 119);
}
static void run_orientation(bool reverse) {
    AbvmVm vm = {0}; memset(vm.header.program_sha256, 0x42, 32);
    memset(test_flash, 0xff, PICO_FLASH_SIZE_BYTES);
    cut_at = -1; calibration_store_init(&vm);
    assert(calibration_store_light_set(1, 81, 119));
    put(90, 190); put(100, 200);
    if (reverse) put(100, 200); /* exercise each target sector */
    uint32_t target = active_offset == CAL_OFFSET_A ? CAL_OFFSET_B : CAL_OFFSET_A;
    uint8_t snapshot[2 * FLASH_SECTOR_SIZE];
    memcpy(snapshot, test_flash + CAL_OFFSET_A, sizeof(snapshot));
    unsigned old_count = 0, new_count = 0;
    const long total = FLASH_SECTOR_SIZE + 3 * FLASH_PAGE_SIZE;
    for (long cut = 0; cut <= total; ++cut) {
        memcpy(test_flash + CAL_OFFSET_A, snapshot, sizeof(snapshot));
        cut_at = -1; calibration_store_init(&vm); verify(100, 200);
        step = 0; cut_at = cut;
        if (setjmp(reset_jump) == 0) put(105, 207);
        cut_at = -1; calibration_store_init(&vm);
        uint32_t a, b, t;
        assert(calibration_store_independent_get(1, false, &a, &t));
        assert(calibration_store_independent_get(1, true, &b, &t));
        if (a == 100 && b == 200) ++old_count;
        else if (a == 105 && b == 207) ++new_count;
        else { fprintf(stderr, "mixed state target=%u cut=%ld: %u,%u\n", target, cut, a, b); abort(); }
        verify(a, b);
    }
    memcpy(test_flash + CAL_OFFSET_A, snapshot, sizeof(snapshot));
    cut_at = -1; calibration_store_init(&vm);
    uint32_t c1[9] = {105}, t1[9] = {20};
    inject_corruption = true;
    assert(!calibration_store_independent_sync(1, 0, c1, t1, NULL, NULL));
    verify(100, 200); inject_corruption = false;
    assert(calibration_store_independent_sync(1, 0, c1, t1, NULL, NULL));
    calibration_store_init(&vm); verify(105, 200);
    printf("target=%c cuts=%ld old=%u new=%u corruption/retry=ok\n", target == CAL_OFFSET_A ? 'A' : 'B', total + 1, old_count, new_count);
}
int main(void) {
    test_flash = malloc(PICO_FLASH_SIZE_BYTES); assert(test_flash);
    run_orientation(false); run_orientation(true);
    free(test_flash); return 0;
}
