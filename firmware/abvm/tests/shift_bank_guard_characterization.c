/* Production selector and installer integration test. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abvm_vm.h"
#include "guard_runtime.h"
#include "calibration_store.h"
#include "calibration_bank_candidate.h"
#include "shift_mode_runtime.h"
#include "light_sensor.h"
#include "light_range_fit.h"
#include "hardware/flash.h"
#define LIGHT_PROFILE_COUNT 9u
#define SHIFT_MODE_SELECTOR_PIN 0u
static AbvmVm vm;
static ShiftModeRuntime physical_shift_mode;
static ShiftIdentityRuntime shift_identity;
static bool shift_checkpoint,shift_mode_interlock_latched;
static bool shift_guard_bank_pending;
static bool gpio_high=true;

uint8_t *test_flash;
uint32_t save_and_disable_interrupts(void){return 0u;}
void restore_interrupts(uint32_t n){(void)n;}
void flash_range_erase(uint32_t offset,size_t size){memset(test_flash+offset,255,size);}
void flash_range_program(uint32_t offset,const uint8_t *data,size_t size){memcpy(test_flash+offset,data,size);}
static bool gpio_get(unsigned pin){(void)pin;return gpio_high;}
static void fail_shift_check(uint32_t now,const char *reason){
 (void)now;(void)reason;shift_mode_interlock_latched=true;vm.status=ABVM_STATUS_PAUSED;
}
bool light_sensor_latest(uint32_t *l,uint32_t *age,uint32_t now){(void)l;(void)age;(void)now;return false;}
bool light_sensor_latest_pair(LightSensorSnapshot *s,uint32_t now){(void)s;(void)now;return false;}
bool photocell_sensor_latest(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){(void)a;(void)v;(void)age;(void)now;return false;}
bool photocell_sensor_latest_second(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){return photocell_sensor_latest(a,v,age,now);}
bool photocell_sensor_latest_third(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){return photocell_sensor_latest(a,v,age,now);}
/* PRODUCTION_APPLY */
/* PRODUCTION_INSTALL */
/* PRODUCTION_SELECTOR */
int main(int argc,char **argv){
 assert(argc==2); FILE *f=fopen(argv[1],"rb");assert(f); fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
 uint8_t *image=malloc((size_t)n);assert(image&&fread(image,1,(size_t)n,f)==(size_t)n);fclose(f);
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);memset(test_flash,255,PICO_FLASH_SIZE_BYTES);
 assert(abvm_init(&vm,image,(size_t)n));assert(guard_runtime_init(&vm));calibration_store_init(&vm);
 uint32_t m[9],mt[9],dt[9];int32_t d[9];
 for(uint8_t i=0;i<9;i++)assert(guard_runtime_get_profile_pair_calibration(i+1,&m[i],&mt[i],&d[i],&dt[i]));
 m[0]+=5u;assert(calibration_store_dual_light_sync(1u,m,mt,d,dt));
 uint16_t c1[9]={1111u},c2[9]={1222u},c3[9]={1333u};
 uint16_t t1[9]={150u},t2[9]={125u},t3[9]={175u};
 assert(calibration_store_photocell_triple_sync(1u,c1,t1,c2,t2,c3,t3));
 apply_saved_light();
 uint32_t actual,at,adt;int32_t ad;uint16_t adc,tol;bool calibrated;
 assert(guard_runtime_get_profile_pair_calibration(1,&actual,&at,&ad,&adt)&&actual==m[0]);
 /* Partial restore must succeed even when other descriptor rows are calibrated. */
 assert(guard_runtime_get_profile_photocell_calibration(1,&adc,&tol,&calibrated)&&adc==1111u&&calibrated);
 assert(guard_runtime_get_profile_photocell2_calibration(1,&adc,&tol,&calibrated)&&adc==1222u&&calibrated);
 assert(guard_runtime_get_profile_photocell3_calibration(1,&adc,&tol,&calibrated)&&adc==1333u&&calibrated);
 assert(guard_runtime_get_profile_photocell_calibration(2,&adc,&tol,&calibrated)&&adc==1200u&&calibrated);
 shift_mode_runtime_reset(&physical_shift_mode);service_physical_shift_mode(0u);service_physical_shift_mode(50u);
 gpio_high=false;service_physical_shift_mode(60u);service_physical_shift_mode(110u);
 assert(calibration_store_selected_shift()==SHIFT_NIGHT);
 assert(!calibration_store_dual_light_get(1,&actual,&ad));
 assert(!calibration_store_photocell_center_get(1,&adc));
 /* Empty Night replaces Day values; missing calibration stays missing. */
 assert(guard_runtime_get_profile_pair_calibration(1,&actual,&at,&ad,&adt)&&actual==0u);
 assert(!guard_runtime_profile_pair_calibrated(1));
 assert(guard_runtime_get_profile_photocell_calibration(1,&adc,&tol,&calibrated)&&!calibrated&&adc==0u);
 apply_saved_light();
 assert(guard_runtime_get_profile_pair_calibration(1,&actual,&at,&ad,&adt)&&actual==0u);
 assert(guard_runtime_get_profile_photocell_calibration(1,&adc,&tol,&calibrated)&&!calibrated&&adc==0u);
 /* A populated Night bank is distinct and restored after a round trip. */
 uint32_t day_mean=m[0];m[0]=9000u;c1[0]=1444u;
 assert(calibration_store_dual_light_sync(1u,m,mt,d,dt));
 assert(calibration_store_photocell_triple_sync(1u,c1,t1,c2,t2,c3,t3));
 gpio_high=true;service_physical_shift_mode(120u);service_physical_shift_mode(170u);
 assert(calibration_store_selected_shift()==SHIFT_DAY);
 assert(guard_runtime_get_profile_pair_calibration(1,&actual,&at,&ad,&adt)&&actual==day_mean);
 assert(guard_runtime_get_profile_photocell_calibration(1,&adc,&tol,&calibrated)&&adc==1111u&&calibrated);
 gpio_high=false;service_physical_shift_mode(180u);service_physical_shift_mode(230u);
 assert(calibration_store_selected_shift()==SHIFT_NIGHT);
 assert(calibration_store_dual_light_get(1,&actual,&ad)&&actual==9000u);
 assert(calibration_store_photocell_center_get(1,&adc)&&adc==1444u);
 assert(guard_runtime_get_profile_pair_calibration(1,&actual,&at,&ad,&adt)&&actual==9000u);
 assert(guard_runtime_get_profile_photocell_calibration(1,&adc,&tol,&calibrated)&&adc==1444u&&calibrated);
 /* An active shift change cannot replace Guard in place: it interlocks until
  * Stop, then a fresh Start path can install the selected bank. */
 vm.status=ABVM_STATUS_RUNNING;gpio_high=true;
 service_physical_shift_mode(240u);service_physical_shift_mode(290u);
 assert(calibration_store_selected_shift()==SHIFT_DAY&&shift_guard_bank_pending);
 assert(shift_mode_interlock_latched&&vm.status==ABVM_STATUS_PAUSED);
 assert(guard_runtime_get_profile_pair_calibration(1,&actual,&at,&ad,&adt)&&actual==9000u);
 vm.status=ABVM_STATUS_STOPPED;
 assert(install_selected_guard_bank());
 assert(guard_runtime_get_profile_pair_calibration(1,&actual,&at,&ad,&adt)&&actual==day_mean);
 assert(guard_runtime_get_profile_photocell_calibration(1,&adc,&tol,&calibrated)&&adc==1111u&&calibrated);
 puts("production selector installs isolated Day/Night Guard calibration banks");
 free(test_flash);free(image);return 0;
}
