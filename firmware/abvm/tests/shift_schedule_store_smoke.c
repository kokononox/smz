#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "calibration_store.c"
#include "optical_return_window.h"
uint8_t *test_flash;
static bool corrupt_write;
uint32_t save_and_disable_interrupts(void){return 0;}
void restore_interrupts(uint32_t n){(void)n;}
void flash_range_erase(uint32_t offset,size_t size){memset(test_flash+offset,255,size);}
void flash_range_program(uint32_t offset,const uint8_t *data,size_t size){
 memcpy(test_flash+offset,data,size);if(corrupt_write)test_flash[offset]^=1;
}
static void load_v4(AbvmVm *vm){
 LegacyCalibrationRecordV4 old={0};old.magic=CAL_MAGIC;old.version=4;old.size=sizeof(old.payload);old.sequence=20;
 memcpy(old.payload.binding,vm->header.program_sha256,32);old.payload.light_mask=1;
 old.payload.light_low[0]=91;old.payload.light_high[0]=109;old.payload.cycle_count=3;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
static void load_v6(AbvmVm *vm){
 LegacyCalibrationRecordV6 old={0};old.magic=CAL_MAGIC;old.version=6;old.size=sizeof(old.payload);old.sequence=30;
 memcpy(old.payload.binding,vm->header.program_sha256,32);
 old.payload.light_mask=1;old.payload.light_low[0]=7;old.payload.light_high[0]=9;
 old.payload.shift_target=1;old.payload.shift_attempts=2;
 old.payload.wake_flags=3;old.payload.wake_recovery=1;old.payload.wake_next_start=1234;
 /* Whatever a v6 record happened to carry where the learned cold start now lives
  * is not a cold start.  The noise is written before the CRC so the record stays
  * valid: a migration that read the padding instead of ignoring it would load a
  * host boot time this machine never had. */
 uint8_t *raw=(uint8_t *)&old.payload;
 raw[sizeof(old.payload)-2]=0xa5;raw[sizeof(old.payload)-1]=0x5a;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
static void load_v7(AbvmVm *vm){
 LegacyCalibrationRecordV7 old={0};old.magic=CAL_MAGIC;old.version=7;old.size=sizeof(old.payload);old.sequence=40;
 memcpy(old.payload.binding,vm->header.program_sha256,32);old.payload.light_mask=1;
 old.payload.light_low[0]=80;old.payload.light_high[0]=120;old.payload.host_boot_s=42;
 old.payload.wake_flags=3;old.payload.shift_attempts=2;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
static void load_v8(AbvmVm *vm){
 LegacyCalibrationRecordV8 old={0};old.magic=CAL_MAGIC;old.version=8;
 old.size=sizeof(old.payload);old.sequence=50;
 memcpy(old.payload.binding,vm->header.program_sha256,32);old.payload.light_mask=1;
 old.payload.light_low[0]=80;old.payload.light_high[0]=120;
 old.payload.light_center[0]=100;old.payload.light_center_mask=1;
 old.payload.light_default_tolerance=20;old.payload.host_boot_s=42;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];
 memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));
 old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
static void load_v9(AbvmVm *vm){
 LegacyCalibrationRecordV9 old={0};old.magic=CAL_MAGIC;old.version=9;
 old.size=sizeof(old.payload);old.sequence=60;
 memcpy(old.payload.binding,vm->header.program_sha256,32);
 old.payload.light_mask=1;old.payload.light_low[0]=80;old.payload.light_high[0]=120;
 old.payload.light_center[0]=100;old.payload.light_center_mask=1;
 old.payload.light_default_tolerance=20;old.payload.host_boot_s=42;
 old.payload.dual_mean_center_half_tenths[0]=3250u;
 old.payload.dual_difference_center_tenths[0]=-750;
 old.payload.dual_light_center_mask=1u;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];
 memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));
 old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
static void load_v12(AbvmVm *vm){
 LegacyCalibrationRecordV12 old={0};old.magic=CAL_MAGIC;old.version=12;
 old.size=sizeof(old.payload);old.sequence=70;
 memcpy(old.payload.binding,vm->header.program_sha256,32);
 old.payload.light_mask=1;old.payload.light_low[0]=80;old.payload.light_high[0]=120;
 old.payload.photocell_center_mask=1u;old.payload.photocell_tolerance_mask=1u;
 old.payload.photocell_adc_center[0]=1234u;
 old.payload.photocell_adc_tolerance[0]=101u;
 old.payload.photocell2_center_mask=1u;old.payload.photocell2_tolerance_mask=1u;
 old.payload.photocell2_adc_center[0]=2345u;
 old.payload.photocell2_adc_tolerance[0]=102u;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];
 memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));
 old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
static void load_v13(AbvmVm *vm){
 LegacyCalibrationRecordV13 old={0};old.magic=CAL_MAGIC;old.version=13u;
 old.size=sizeof(old.payload);old.sequence=80u;
 memcpy(old.payload.binding,vm->header.program_sha256,32u);
 old.payload.light_mask=1u;old.payload.light_low[0]=81u;old.payload.light_high[0]=119u;
 old.payload.light_center[0]=100u;old.payload.light_center_mask=1u;
 old.payload.light_default_tolerance=20u;
 old.payload.dual_mean_center_half_tenths[0]=3250u;
 old.payload.dual_difference_center_tenths[0]=-750;
 old.payload.dual_light_center_mask=1u;
 old.payload.photocell3_center_mask=1u;old.payload.photocell3_adc_center[0]=3456u;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];
 memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));
 old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
static void load_v14(AbvmVm *vm){
 LegacyCalibrationRecordV14 old={0};old.magic=CAL_MAGIC;old.version=14u;
 old.size=sizeof(old.payload);old.sequence=90u;
 memcpy(old.payload.binding,vm->header.program_sha256,32u);
 old.payload.day_bank.light_mask=1u;
 old.payload.day_bank.light_low[0]=91u;old.payload.day_bank.light_high[0]=109u;
 old.payload.night_bank.light_mask=1u;
 old.payload.night_bank.light_low[0]=71u;old.payload.night_bank.light_high[0]=129u;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];
 memcpy(bytes,&old.sequence,sizeof(old.sequence));
 memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));
 old.crc32=crc32_bytes(bytes,sizeof(bytes));
 memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
}
int main(void){
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);memset(test_flash,255,PICO_FLASH_SIZE_BYTES);
 AbvmVm vm={0};memset(vm.header.program_sha256,0x11,32);load_v4(&vm);calibration_store_init(&vm);
 uint32_t lo,hi;assert(calibration_store_light_get(1,&lo,&hi)&&lo==91&&hi==109);
 assert(calibration_store_cycle_count()==3&&calibration_store_shift_target()==0);
 assert(calibration_store_shift_begin(2,2));assert(calibration_store_cycle_count()==3);
 assert(calibration_store_shift_target()==2&&calibration_store_shift_attempts()==1&&calibration_store_cycle_armed());
 calibration_store_init(&vm);assert(calibration_store_shift_target()==2&&calibration_store_shift_attempts()==1);
 assert(calibration_store_shift_begin(2,2));assert(!calibration_store_shift_begin(2,2));
 assert(calibration_store_shift_attempts()==2&&calibration_store_cycle_count()==3);
 corrupt_write=true;assert(!calibration_store_shift_complete());
 assert(calibration_store_shift_attempts()==2&&calibration_store_cycle_count()==3);corrupt_write=false;
 calibration_store_init(&vm);assert(calibration_store_shift_attempts()==2); /* previous A/B record survived */
 assert(calibration_store_shift_complete());assert(!calibration_store_shift_target()&&!calibration_store_shift_attempts());
 assert(!calibration_store_cycle_count()&&!calibration_store_cycle_armed());
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==91&&hi==109);
 assert(calibration_store_shift_begin(1,2));corrupt_write=true;
 assert(!calibration_store_shift_begin(2,2));assert(calibration_store_shift_attempts()==1&&calibration_store_shift_target()==1);
 corrupt_write=false;assert(calibration_store_shift_clear());
 vm.header.program_sha256[0]=0x22;calibration_store_init(&vm);assert(!calibration_store_shift_target());
 /* The learned cold start is the field v6 carried as padding.  A v6 record has to
  * migrate with that field empty, with every field the two versions share intact,
  * and a value learned afterwards has to survive a reload with the decision it
  * travelled with. */
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);load_v6(&vm);calibration_store_init(&vm);
 WakeStoreState wake={0};assert(calibration_store_wake_get(&wake));
 assert(wake.host_asleep&&wake.pending&&wake.recovery_attempts==1&&wake.next_start==1234);
 assert(wake.host_boot_s==0);
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==7&&hi==9);
 assert(calibration_store_shift_target()==1&&calibration_store_shift_attempts()==2);
 wake.host_boot_s=31;assert(calibration_store_wake_set(&wake));
 calibration_store_init(&vm);
 WakeStoreState reloaded={0};assert(calibration_store_wake_get(&reloaded));
 assert(reloaded.host_boot_s==31&&reloaded.next_start==1234&&reloaded.recovery_attempts==1);
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);load_v7(&vm);calibration_store_init(&vm);
 assert(calibration_store_light_tolerance()==10u);
 assert(calibration_store_wake_get(&wake)&&wake.host_boot_s==42&&wake.host_asleep&&wake.pending);
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==80&&hi==120);
 uint32_t lows[9]={80},highs[9]={115},centers[9]={100},saved_center=0;
 assert(calibration_store_light_sync(1,lows,highs,centers,20));
 calibration_store_init(&vm);assert(calibration_store_light_tolerance()==20u);
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==80&&hi==115);
 assert(calibration_store_light_center(1,&saved_center)&&saved_center==100);
 assert(calibration_store_wake_get(&wake)&&wake.host_boot_s==42);
 corrupt_write=true;highs[0]=110;assert(!calibration_store_light_sync(1,lows,highs,centers,30));
 assert(calibration_store_light_tolerance()==20u&&calibration_store_light_get(1,&lo,&hi)&&hi==115);
 corrupt_write=false;calibration_store_init(&vm);assert(calibration_store_light_tolerance()==20u);
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);load_v8(&vm);calibration_store_init(&vm);
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==80&&hi==120);
 assert(calibration_store_light_center(1,&saved_center)&&saved_center==100);
 assert(calibration_store_light_tolerance()==20u);
 uint32_t mean=0;int32_t difference=0;
 assert(!calibration_store_dual_light_get(1,&mean,&difference));
 uint32_t means[9]={3250u},mean_tolerances[9]={80u};
 int32_t differences[9]={-750};uint32_t difference_tolerances[9]={40u};
 assert(calibration_store_dual_light_sync(1,means,mean_tolerances,
        differences,difference_tolerances));
 calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3250u&&difference==-750);
 uint32_t saved_mean_tolerance=0,saved_difference_tolerance=0;
 assert(calibration_store_dual_light_tolerance_get(
        1,&saved_mean_tolerance,&saved_difference_tolerance)&&
        saved_mean_tolerance==80u&&saved_difference_tolerance==40u);
 uint32_t second_means[9]={0},second_mean_tolerances[9]={0};
 int32_t second_differences[9]={0};uint32_t second_difference_tolerances[9]={0};
 second_means[2]=8750u;second_differences[2]=1250;
 second_mean_tolerances[2]=100u;second_difference_tolerances[2]=50u;
 assert(calibration_store_dual_light_sync((uint16_t)(1u<<2),
        second_means,second_mean_tolerances,second_differences,
        second_difference_tolerances));
 calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3250u&&difference==-750);
 assert(calibration_store_dual_light_get(3,&mean,&difference)&&
        mean==8750u&&difference==1250);
 assert(calibration_store_dual_light_tolerance_get(
        3,&saved_mean_tolerance,&saved_difference_tolerance)&&
        saved_mean_tolerance==100u&&saved_difference_tolerance==50u);
 assert(calibration_store_light_center(1,&saved_center)&&saved_center==100);
 assert(calibration_store_light_tolerance()==20u);
 corrupt_write=true;means[0]=3300u;
 mean_tolerances[0]=90u;
 assert(!calibration_store_dual_light_sync(1,means,mean_tolerances,
        differences,difference_tolerances));
 corrupt_write=false;calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3250u&&difference==-750);
 assert(calibration_store_dual_light_tolerance_get(
        1,&saved_mean_tolerance,&saved_difference_tolerance)&&
        saved_mean_tolerance==80u&&saved_difference_tolerance==40u);
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);load_v9(&vm);
 calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3250u&&difference==-750);
 assert(!calibration_store_dual_light_tolerance_get(
        1,&saved_mean_tolerance,&saved_difference_tolerance));
 means[0]=3300u;mean_tolerances[0]=90u;differences[0]=-700;
 difference_tolerances[0]=50u;
 assert(calibration_store_dual_light_sync(1,means,mean_tolerances,
        differences,difference_tolerances));
 calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3300u&&difference==-700);
 assert(calibration_store_dual_light_tolerance_get(
        1,&saved_mean_tolerance,&saved_difference_tolerance)&&
        saved_mean_tolerance==90u&&saved_difference_tolerance==50u);
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);load_v12(&vm);
 calibration_store_init(&vm);
 uint16_t photo1=0u,photo2=0u,photo3=0u;
 assert(calibration_store_photocell_center_get(1,&photo1)&&photo1==1234u);
 assert(calibration_store_photocell2_center_get(1,&photo2)&&photo2==2345u);
 assert(!calibration_store_photocell3_center_get(1,&photo3));
 uint16_t c1[9]={1235u},t1[9]={103u},c2[9]={2346u},t2[9]={104u};
 uint16_t c3[9]={3456u},t3[9]={105u};
 assert(calibration_store_photocell_triple_sync(1u,c1,t1,c2,t2,c3,t3));
 calibration_store_init(&vm);
 assert(calibration_store_photocell_center_get(1,&photo1)&&photo1==1235u);
 assert(calibration_store_photocell2_center_get(1,&photo2)&&photo2==2346u);
 assert(calibration_store_photocell3_center_get(1,&photo3)&&photo3==3456u);
 assert(calibration_store_photocell3_tolerance_get(1,&photo3)&&photo3==105u);
 c3[0]=4096u;
 assert(!calibration_store_photocell_triple_sync(1u,c1,t1,c2,t2,c3,t3));
 assert(calibration_store_photocell3_center_get(1,&photo3)&&photo3==3456u);
 means[0]=3330u;mean_tolerances[0]=100u;differences[0]=-680;
 difference_tolerances[0]=60u;c3[0]=3456u;
 assert(calibration_store_dual_light_triple_sync(1u,means,mean_tolerances,
        differences,difference_tolerances,c1,t1,1u,c2,t2,1u,c3,t3,1u));
 calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3330u&&difference==-680);
 assert(calibration_store_photocell_center_get(1,&photo1)&&photo1==1235u);
 assert(calibration_store_photocell2_center_get(1,&photo2)&&photo2==2346u);
 assert(calibration_store_photocell3_center_get(1,&photo3)&&photo3==3456u);
 /* A v13 record migrates its only calibration set to Day; Night remains empty.
  * Saving Night must not change Day, and both copies survive a reload. */
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);load_v13(&vm);calibration_store_init(&vm);
 assert(calibration_store_selected_shift()==SHIFT_DAY);
 /* Epochs are process-local and fail closed rather than wrapping. */
 OpticalEpoch exhausted={UINT32_MAX-1u,false};uint32_t e=0u, bank_epoch=0u, bank_next=0u;
 optical_epoch_advance(&exhausted);assert(optical_epoch_get(&exhausted,&e)&&e==UINT32_MAX);
 optical_epoch_advance(&exhausted);assert(!optical_epoch_get(&exhausted,&e));
 optical_epoch_advance(&exhausted);assert(!optical_epoch_get(&exhausted,&e));
 assert(calibration_store_bank_epoch(&bank_epoch));
 assert(calibration_store_select_shift(SHIFT_DAY));
 assert(calibration_store_bank_epoch(&bank_next)&&bank_next==bank_epoch);
 OpticalReturnWindow window;uint32_t ts[5]={1000u,1000u,1000u,1000u,1000u};
 assert(optical_return_init(&window,bank_epoch,1u,1u,2u,50u,100u,200u));
 assert(optical_return_observe(&window,bank_epoch,1u,1u,1000u,ts,0x1fu,true,true,false)==OPTICAL_RETURN_WAIT);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_store_select_shift(SHIFT_DAY));
 assert(calibration_store_bank_epoch(&bank_next)&&bank_next==bank_epoch+2u);
 assert(optical_return_observe(&window,bank_next,1u,1u,1000u,ts,0x1fu,true,true,false)==OPTICAL_RETURN_CONTEXT_CHANGED);
 assert(optical_return_observe(&window,bank_epoch,1u,1u,1000u,ts,0x1fu,true,true,false)==OPTICAL_RETURN_CONTEXT_CHANGED);
 bank_epoch=bank_next;
 assert(!calibration_store_select_shift(SHIFT_GLOBAL));
 assert(calibration_store_selected_shift()==SHIFT_GLOBAL);
 assert(calibration_store_bank_epoch(&bank_next)&&bank_next==bank_epoch+1u);
 assert(calibration_store_select_shift(SHIFT_DAY));
 assert(calibration_store_bank_epoch(&bank_next)&&bank_next==bank_epoch+2u);
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==81u&&hi==119u);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3250u&&difference==-750);
 assert(calibration_store_photocell3_center_get(1,&photo3)&&photo3==3456u);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(!calibration_store_light_get(1,&lo,&hi));
 uint32_t night_lows[9]={150u},night_highs[9]={170u},night_centers[9]={160u};
 assert(calibration_store_light_sync(1u,night_lows,night_highs,night_centers,20u));
 assert(calibration_store_select_shift(SHIFT_DAY));
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==81u&&hi==119u);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==150u&&hi==170u);
 assert(calibration_store_bank_epoch(&bank_epoch));
 calibration_store_init(&vm);
 assert(calibration_store_bank_epoch(&bank_next)&&bank_next==bank_epoch+1u);
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==81u&&hi==119u);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==150u&&hi==170u);
 means[0]=4440u;mean_tolerances[0]=120u;differences[0]=900;
 difference_tolerances[0]=70u;c3[0]=3500u;corrupt_write=true;
 assert(!calibration_store_dual_light_triple_sync(1u,means,mean_tolerances,
        differences,difference_tolerances,c1,t1,1u,c2,t2,1u,c3,t3,1u));
 corrupt_write=false;calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&mean,&difference)&&
        mean==3250u&&difference==-750);
 assert(calibration_store_photocell3_center_get(1,&photo3)&&photo3==3456u);
 /* v14 retains both shift banks during v15 migration; the new marker starts
  * blank and each subsequent set/clear is atomic and durable. */
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);load_v14(&vm);calibration_store_init(&vm);
 assert(calibration_store_selected_shift()==SHIFT_DAY);
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==91u&&hi==109u);
 assert(!calibration_store_handoff_wait_pending());
 assert(calibration_store_handoff_wait_set(SHIFT_DAY));
 calibration_store_init(&vm);
 assert(calibration_store_handoff_wait_pending());
 assert(calibration_store_handoff_wait_origin()==SHIFT_DAY);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==71u&&hi==129u);
 assert(calibration_store_handoff_wait_set(SHIFT_GLOBAL));
 calibration_store_init(&vm);
 assert(calibration_store_handoff_wait_pending());
 assert(calibration_store_handoff_wait_origin()==SHIFT_GLOBAL);
 assert(calibration_store_handoff_wait_unknown());
 assert(!calibration_store_handoff_bind_target(SHIFT_GLOBAL));
 corrupt_write=true;assert(!calibration_store_handoff_bind_target(SHIFT_DAY));
 assert(calibration_store_handoff_wait_unknown());
 corrupt_write=false;calibration_store_init(&vm);
 assert(calibration_store_handoff_wait_unknown());
 assert(calibration_store_handoff_bind_target(SHIFT_DAY));
 calibration_store_init(&vm);
 assert(calibration_store_handoff_wait_pending());
 assert(calibration_store_handoff_wait_origin()==SHIFT_GLOBAL);
 assert(calibration_store_handoff_bound_target()==SHIFT_DAY);
 assert(!calibration_store_handoff_wait_unknown());
 assert(!calibration_store_handoff_bind_target(SHIFT_NIGHT));
 corrupt_write=true;assert(!calibration_store_handoff_wait_clear());
 assert(calibration_store_handoff_wait_pending());
 corrupt_write=false;calibration_store_init(&vm);
 assert(calibration_store_handoff_wait_pending());
 assert(calibration_store_handoff_wait_clear());
 calibration_store_init(&vm);assert(!calibration_store_handoff_wait_pending());
 assert(calibration_store_select_shift(SHIFT_DAY));
 assert(calibration_store_light_get(1,&lo,&hi)&&lo==91u&&hi==109u);
 free(test_flash);puts("actual NVM migration, paired centers/tolerances, atomic save and rollback passed");return 0;
}
