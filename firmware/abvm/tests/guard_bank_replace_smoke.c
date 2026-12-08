#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

bool light_sensor_latest(uint32_t *l,uint32_t *age,uint32_t now){(void)now;*l=1000u;*age=0u;return true;}
bool light_sensor_latest_pair(LightSensorSnapshot *s,uint32_t now){
 (void)now;*s=(LightSensorSnapshot){.primary_valid=true,.secondary_present=true,
  .secondary_valid=true,.primary_lux_tenths=1000u,.secondary_lux_tenths=1000u};return true;
}
bool photocell_sensor_latest(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){
 (void)now;*a=1000u;*v=0u;*age=0u;return true;
}
bool photocell_sensor_latest_second(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){return photocell_sensor_latest(a,v,age,now);}
bool photocell_sensor_latest_third(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){return photocell_sensor_latest(a,v,age,now);}
static void check_pair(uint8_t id,bool calibrated,uint32_t expected){
 uint32_t m,mt,dt;int32_t d;
 assert(guard_runtime_profile_pair_calibrated(id)==calibrated);
 assert(guard_runtime_get_profile_pair_calibration(id,&m,&mt,&d,&dt)&&m==expected);
}
static void check_photo(uint8_t id,unsigned n,bool expected_valid,uint16_t expected_center){
 uint16_t c,t;bool valid;
 bool ok=n==0?guard_runtime_get_profile_photocell_calibration(id,&c,&t,&valid):
         n==1?guard_runtime_get_profile_photocell2_calibration(id,&c,&t,&valid):
              guard_runtime_get_profile_photocell3_calibration(id,&c,&t,&valid);
 assert(ok&&valid==expected_valid&&c==expected_center);
}
int main(int argc,char **argv){
 assert(argc==2 || argc==3);FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
 uint8_t *image=malloc((size_t)n);assert(image&&fread(image,1,(size_t)n,f)==(size_t)n);fclose(f);
 GuardProgramTolerances original[9],snapshot;
 assert(!guard_runtime_program_tolerances(1u,&snapshot));
 AbvmVm vm;assert(abvm_init(&vm,image,(size_t)n));assert(guard_runtime_init(&vm));
 if(argc==3){GuardBankCalibration empty={0}, snapshot_bank;uint32_t before,after;
  assert(!guard_runtime_program_calibration(&snapshot_bank));
  assert(!guard_runtime_program_tolerances(1u,&snapshot));
  assert(guard_runtime_calibration_epoch(&before));
  assert(!guard_runtime_replace_bank_calibration(&empty));
  assert(guard_runtime_calibration_epoch(&after)&&before==after);
  free(image);puts("older Guard version remains unchanged");return 0;}
 assert(!guard_runtime_program_tolerances(0u,&snapshot));
 assert(!guard_runtime_program_tolerances(10u,&snapshot));
 assert(!guard_runtime_program_tolerances(1u,NULL));
 for(uint8_t id=1u;id<=9u;id++){
  uint32_t mean,mt,dt;int32_t diff;uint16_t center,tol;bool calibrated;
  assert(guard_runtime_program_tolerances(id,&original[id-1u]));
  assert(guard_runtime_get_profile_pair_calibration(id,&mean,&mt,&diff,&dt));
  assert(original[id-1u].mean_half_tenths==mt&&original[id-1u].difference_tenths==dt);
  assert(guard_runtime_get_profile_photocell_calibration(id,&center,&tol,&calibrated));
  assert(original[id-1u].photocell_adc[0]==tol);
  assert(guard_runtime_get_profile_photocell2_calibration(id,&center,&tol,&calibrated));
  assert(original[id-1u].photocell_adc[1]==tol);
  assert(guard_runtime_get_profile_photocell3_calibration(id,&center,&tol,&calibrated));
  assert(original[id-1u].photocell_adc[2]==tol);
 }
 GuardBankCalibration day={0},night={0};GuardBankCalibrationRow *r=&day.rows[0];
 r->dual_calibrated=true;r->mean_center_half_tenths=2100u;r->mean_tolerance_half_tenths=50u;
 r->difference_center_tenths=-30;r->difference_tolerance_tenths=20u;
 for(unsigned j=0;j<3;j++){r->photocell_calibrated[j]=true;r->photocell_center[j]=(uint16_t)(1100u+j*100u);r->photocell_tolerance[j]=100u;}
 night.rows[8]=*r;night.rows[8].mean_center_half_tenths=9900u;
 night.rows[8].photocell_center[2]=2200u;
 uint32_t e,e2;assert(guard_runtime_calibration_epoch(&e));
 assert(guard_runtime_replace_bank_calibration(&day));
 assert(guard_runtime_calibration_epoch(&e2)&&e2==e+1u);e=e2;
 check_pair(1,true,2100u);check_pair(9,false,0u);
 for(unsigned j=0;j<3;j++){check_photo(1,j,true,(uint16_t)(1100u+j*100u));check_photo(9,j,false,0u);}
 /* Invalid data in the LAST row must not leave earlier rows partially applied. */
 GuardBankCalibration invalid=night;invalid.rows[8].photocell_tolerance[2]=0u;
 assert(!guard_runtime_replace_bank_calibration(&invalid));
 assert(guard_runtime_calibration_epoch(&e2)&&e2==e);check_pair(1,true,2100u);check_pair(9,false,0u);
 invalid=night;invalid.rows[8].mean_tolerance_half_tenths=0u;
 assert(!guard_runtime_replace_bank_calibration(&invalid));
 assert(guard_runtime_calibration_epoch(&e2)&&e2==e);check_pair(1,true,2100u);
 assert(!guard_runtime_replace_bank_calibration(NULL));
 assert(guard_runtime_replace_bank_calibration(&night));
 assert(guard_runtime_calibration_epoch(&e2)&&e2==e+1u);e=e2;
 check_pair(1,false,0u);check_pair(9,true,9900u);
 for(unsigned j=0;j<3;j++)check_photo(1,j,false,0u);
 check_photo(9,2,true,2200u);
 /* Guard running or paused rejects replacement without changing values/epoch. */
 assert(guard_runtime_start(0u));assert(!guard_runtime_replace_bank_calibration(&day));
 assert(guard_runtime_pause());assert(!guard_runtime_replace_bank_calibration(&day));
 assert(guard_runtime_calibration_epoch(&e2)&&e2==e);check_pair(9,true,9900u);
 guard_runtime_stop();assert(guard_runtime_replace_bank_calibration(&day));
 check_pair(1,true,2100u);check_pair(9,false,0u);
 GuardBankCalibration empty={0};
 /* Garbage in uncalibrated rows must be ignored, not imported. */
 empty.rows[0].mean_center_half_tenths=UINT32_MAX;
 empty.rows[0].photocell_center[0]=UINT16_MAX;
 assert(guard_runtime_replace_bank_calibration(&empty));
 for(uint8_t i=1u;i<=9u;i++){check_pair(i,false,0u);for(unsigned j=0;j<3;j++)check_photo(i,j,false,0u);}
 /* Mutable replacement must not contaminate program provenance. */
 for(uint8_t id=1u;id<=9u;id++){
  assert(guard_runtime_program_tolerances(id,&snapshot));
  assert(snapshot.mean_half_tenths==original[id-1u].mean_half_tenths);
  assert(snapshot.difference_tenths==original[id-1u].difference_tenths);
  for(unsigned j=0;j<3;j++)assert(snapshot.photocell_adc[j]==original[id-1u].photocell_adc[j]);
 }
 /* Failed reload cannot expose the previous program's snapshot. */
 assert(!guard_runtime_init(NULL));
 assert(!guard_runtime_program_tolerances(1u,&snapshot));
 assert(guard_runtime_init(&vm));
 for(uint8_t id=1u;id<=9u;id++){
  assert(guard_runtime_program_tolerances(id,&snapshot));
  assert(snapshot.mean_half_tenths==original[id-1u].mean_half_tenths);
  assert(snapshot.difference_tenths==original[id-1u].difference_tenths);
  for(unsigned j=0;j<3;j++)assert(snapshot.photocell_adc[j]==original[id-1u].photocell_adc[j]);
 }
 free(image);puts("complete Guard bank replacement validation and no-leak passed");return 0;
}
