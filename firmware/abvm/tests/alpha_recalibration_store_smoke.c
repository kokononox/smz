/* Production extension layout, host flash model only; not RP2040 hardware. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "calibration_store.c"

uint8_t *test_flash;

uint32_t save_and_disable_interrupts(void) { return 0u; }
void restore_interrupts(uint32_t irq) { (void)irq; }
void flash_range_erase(uint32_t offset,size_t size) {
    assert(offset%FLASH_SECTOR_SIZE==0u&&size==FLASH_SECTOR_SIZE);
    memset(test_flash+offset,0xffu,size);
}
void flash_range_program(uint32_t offset,const uint8_t *src,size_t size) {
    assert(offset%FLASH_PAGE_SIZE==0u&&size%FLASH_PAGE_SIZE==0u);
    for(size_t i=0;i<size;i++)test_flash[offset+i]&=src[i];
}

int main(void) {
    test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
    memset(test_flash,0xffu,PICO_FLASH_SIZE_BYTES);
    AbvmVm vm={0};memset(vm.header.program_sha256,0x37u,32u);
    calibration_store_init(&vm);
    uint32_t center1[9]={100u},tolerance1[9]={20u};
    uint32_t center2[9]={200u},tolerance2[9]={25u};
    assert(calibration_store_independent_sync(1u,1u,center1,tolerance1,
                                               center2,tolerance2));
    /* Simulate a valid legacy v1 extension with no appended latch record. */
    memset((uint8_t *)flash_record(active_offset)+ALPHA_RECAL_STATE_OFFSET,
           0xffu,sizeof(AlphaRecalibrationState));
    calibration_store_init(&vm);
    uint32_t center=0u,tolerance=0u;
    assert(calibration_store_independent_get(1u,false,&center,&tolerance));
    assert(center==100u&&tolerance==20u);
    assert(calibration_store_recal_required_mask()==0u);

    assert(calibration_store_recal_required_mark(3u));
    assert(calibration_store_recal_required_mark(8u));
    calibration_store_init(&vm);
    uint16_t both=(uint16_t)((1u<<2u)|(1u<<7u));
    assert(calibration_store_recal_required_mask()==both);
    assert(calibration_store_recal_required_clear(3u));
    calibration_store_init(&vm);
    assert(calibration_store_recal_required_mask()==(uint16_t)(1u<<7u));
    assert(calibration_store_recal_required_clear(8u));
    calibration_store_init(&vm);
    assert(calibration_store_recal_required_mask()==0u);
    assert(calibration_store_independent_get(1u,true,&center,&tolerance));
    assert(center==200u&&tolerance==25u);
    puts("PASS production-layout recalibration extension and legacy read");
    free(test_flash);
    return 0;
}