/* Host-only integration: actual Guard, experimental calibration service and
 * calibration store; simulated sensors, flash, VM. Never deploy on hardware. */
#include <setjmp.h>
#include <stdlib.h>
#include "calibration_store.h"
#include "hardware/flash.h"
#define calibration_store_init mock_calibration_store_init
#define calibration_store_independent_get mock_calibration_store_independent_get
#define calibration_store_independent_sync mock_calibration_store_independent_sync
#define calibration_store_light_get mock_calibration_store_light_get
#define calibration_store_light_tolerance mock_calibration_store_light_tolerance
#define calibration_store_light_center mock_calibration_store_light_center
#define calibration_store_light_sync mock_calibration_store_light_sync
#define calibration_store_dual_light_get mock_calibration_store_dual_light_get
#define calibration_store_dual_light_tolerance_get mock_calibration_store_dual_light_tolerance_get
#define calibration_store_dual_light_sync mock_calibration_store_dual_light_sync
#define calibration_store_photocell_center_get mock_calibration_store_photocell_center_get
#define calibration_store_photocell_tolerance_get mock_calibration_store_photocell_tolerance_get
#define calibration_store_photocell2_center_get mock_calibration_store_photocell2_center_get
#define calibration_store_photocell2_tolerance_get mock_calibration_store_photocell2_tolerance_get
#define calibration_store_photocell_sync mock_calibration_store_photocell_sync
#define calibration_store_photocell_pair_sync mock_calibration_store_photocell_pair_sync
#define calibration_store_revision mock_calibration_store_revision
#define calibration_store_sound_set mock_calibration_store_sound_set
#include "alpha_joint_recovery_fixture_generated.h"
#undef calibration_store_init
#undef calibration_store_independent_get
#undef calibration_store_independent_sync
#undef calibration_store_light_get
#undef calibration_store_light_tolerance
#undef calibration_store_light_center
#undef calibration_store_light_sync
#undef calibration_store_dual_light_get
#undef calibration_store_dual_light_tolerance_get
#undef calibration_store_dual_light_sync
#undef calibration_store_photocell_center_get
#undef calibration_store_photocell_tolerance_get
#undef calibration_store_photocell2_center_get
#undef calibration_store_photocell2_tolerance_get
#undef calibration_store_photocell_sync
#undef calibration_store_photocell_pair_sync
#undef calibration_store_revision
#undef calibration_store_sound_set

uint8_t *test_flash;
static jmp_buf reset_jump;
static long cut_at=-1, flash_step;
static bool bad_extension;
static bool drop_extension;
static unsigned erase_calls;
static uint16_t fixture_calibration_mask=0x1ffu;
uint32_t save_and_disable_interrupts(void){return 0;}
void restore_interrupts(uint32_t value){(void)value;}
static void maybe_cut(void){if(cut_at>=0 && flash_step++==cut_at)longjmp(reset_jump,1);}
void flash_range_erase(uint32_t offset,size_t length){
 assert(length==FLASH_SECTOR_SIZE && offset%FLASH_SECTOR_SIZE==0);++erase_calls;
 for(size_t i=0;i<length;i++){maybe_cut();test_flash[offset+i]=0xff;}
}
void flash_range_program(uint32_t offset,const uint8_t *data,size_t length){
 assert(offset%FLASH_PAGE_SIZE==0 && length%FLASH_PAGE_SIZE==0);
 for(size_t i=0;i<length;i++){
  maybe_cut();
  if(!(drop_extension && offset%FLASH_SECTOR_SIZE==2*FLASH_PAGE_SIZE))
   test_flash[offset+i]&=data[i];
 }
 if(bad_extension && offset%FLASH_SECTOR_SIZE==2*FLASH_PAGE_SIZE)
  test_flash[offset]&=0xfe;
}
static void boot(void){
 assert(guard_runtime_init(&vm));calibration_runtime_init(&vm);
}
static void fixture(void){
 cut_at=-1;bad_extension=false;drop_extension=false;flash_step=0;erase_calls=0;
 mock_keyboard_busy=false;mock_mouse_busy=false;mock_mouse_releasing=false;
 memset(test_flash,0xff,PICO_FLASH_SIZE_BYTES);make_descriptor();memset(&vm,0,sizeof(vm));
 memset(vm.header.program_sha256,0x42,32);
 calibration_store_init(&vm);
 uint32_t x[9],y[9],n[9];
 for(unsigned i=0;i<9;i++){x[i]=100u+400u*i;y[i]=200u+400u*i;n[i]=20u;}
 assert(calibration_store_independent_sync(fixture_calibration_mask,
        fixture_calibration_mask,x,n,y,n));
 boot();assert(center(false)==100u && center(true)==200u);
 live_pair_available=true;photocell_live_available=false;
 live_pair=(LightSensorSnapshot){.primary_valid=true,.secondary_present=true,
  .secondary_valid=true,.primary_lux_tenths=100u,.secondary_lux_tenths=200u};
 assert(guard_runtime_start(0));
 guard_runtime_observe_pair(&vm,100u,200u,0u);
 guard_runtime_observe_pair(&vm,100u,200u,1u);
 assert(guard_runtime_active_profile()==1u);
 vm.status=ABVM_STATUS_RUNNING;vm.route_id=5u;
 GuardRuntimeEvent event;while(guard_runtime_take_event(&event)){}
}
static uint32_t stored(bool second){uint32_t c=0,n=0;
 assert(calibration_store_independent_get(1u,second,&c,&n));assert(n==20);return c;}
static void recover(bool second){
 if(second)live_pair.secondary_lux_tenths=245u;else live_pair.primary_lux_tenths=145u;
 for(uint32_t t=1000;t<6000;t+=250){step(t);assert(center(second)==(second?200u:100u));}
 step(6000);assert(center(second)==(second?245u:145u));
 assert(stored(false)==100u&&stored(true)==200u); /* deferred during Guard */
}
static void test_success(bool second){
 fixture();recover(second);guard_runtime_stop();calibration_runtime_service(6010);
 assert(stored(false)==(second?100u:145u));assert(stored(true)==(second?245u:200u));
 boot();assert(center(false)==(second?100u:145u));assert(center(true)==(second?245u:200u));
}
static void test_reset_before_deferred_save(void){
 fixture();recover(false);boot();
 assert(center(false)==100u&&center(true)==200u);
}
static void test_bad_write_retry(void){
 fixture();recover(false);guard_runtime_stop();unsigned old=erase_calls;
 bad_extension=true;calibration_runtime_service(6010);assert(erase_calls==old+1);
 assert(center(false)==145u&&stored(false)==100u);
 bad_extension=false;calibration_runtime_service(11009);assert(erase_calls==old+1);
 calibration_runtime_service(11010);assert(erase_calls==old+2);
 assert(stored(false)==145u);boot();assert(center(false)==145u&&center(true)==200u);
}
static void test_powercut_recovery_save(void){
 const long cuts[]={0,2048,4095,4096,4200,4351,4352,4500,4863,4864};
 for(size_t i=0;i<sizeof(cuts)/sizeof(cuts[0]);i++){
  fixture();recover(false);guard_runtime_stop();flash_step=0;cut_at=cuts[i];
  if(setjmp(reset_jump)==0)calibration_runtime_service(6010);
  cut_at=-1;boot();uint32_t c=center(false);
  if(c!=100u&&c!=145u){fprintf(stderr,"mixed center at cut %ld: %u\n",cuts[i],c);abort();}
  assert(center(true)==200u);assert(stored(false)==c);
 }
}
static void test_ambiguous_midpoint(void){
 fixture();uint32_t x[9],y[9],n[9];
 for(unsigned i=0;i<9;i++){x[i]=100u+400u*i;y[i]=200u+400u*i;n[i]=20u;}
 x[1]=100u;y[1]=150u;
 assert(guard_runtime_set_independent_calibrations_mask(0x1ffu,x,n,0x1ffu,y,n));
 assert(guard_runtime_alpha_joint_probe(100u,200u)==1u);
 assert(guard_runtime_alpha_joint_probe(100u,150u)==2u);
 assert(guard_runtime_alpha_joint_probe(100u,175u)==0u);
 live_pair.primary_lux_tenths=100u;live_pair.secondary_lux_tenths=175u;
 step(1000);step(1999);assert(vm.status==ABVM_STATUS_RUNNING);
 step(2000);assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
 assert(center(false)==100u&&center(true)==200u);
 assert(stored(false)==100u&&stored(true)==200u);
}
static void test_switch_interrupts_and_dual_drift(void){
 fixture();live_pair.primary_lux_tenths=145u;
 for(uint32_t t=1000;t<=3000;t+=250)step(t);
 live_pair.primary_lux_tenths=500u;live_pair.secondary_lux_tenths=600u;step(3250);
 live_pair.primary_lux_tenths=145u;live_pair.secondary_lux_tenths=200u;
 for(uint32_t t=3500;t<8500;t+=250){step(t);assert(center(false)==100u);}
 step(8500);assert(center(false)==145u);
 guard_runtime_stop();calibration_runtime_service(8510);boot();assert(center(false)==145u);
 fixture();live_pair.primary_lux_tenths=145u;live_pair.secondary_lux_tenths=245u;
 for(uint32_t t=1000;t<=6500;t+=250)step(t);
 assert(center(false)==100u&&center(true)==200u);
 guard_runtime_stop();calibration_runtime_service(6510);boot();
 assert(center(false)==100u&&center(true)==200u);
}
int main(void){
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
 test_success(false);test_success(true);test_reset_before_deferred_save();
 test_bad_write_retry();test_powercut_recovery_save();
 test_ambiguous_midpoint();test_switch_interrupts_and_dual_drift();
 free(test_flash);puts("PASS real Guard + recovery + store with mocked sensors, VM and flash; ambiguity, scene switch, 10 modeled power cuts");
 return 0;
}
