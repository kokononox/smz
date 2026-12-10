/* Real store and Guard; fake hardware and flash only. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../pico/calibration_store.c"
#include "calibration_bank_candidate.h"
#include "calibration_bank_install.h"
#include "light_sensor.h"
uint8_t *test_flash;
uint32_t save_and_disable_interrupts(void){return 0u;}
void restore_interrupts(uint32_t n){(void)n;}
void flash_range_erase(uint32_t off,size_t n){memset(test_flash+off,255,n);}
void flash_range_program(uint32_t off,const uint8_t *p,size_t n){memcpy(test_flash+off,p,n);}
bool light_sensor_latest(uint32_t *l,uint32_t *age,uint32_t now){(void)now;*l=1000u;*age=0u;return true;}
bool light_sensor_latest_pair(LightSensorSnapshot *s,uint32_t now){(void)now;*s=(LightSensorSnapshot){.primary_valid=true,.secondary_present=true,.secondary_valid=true,.primary_lux_tenths=1000u,.secondary_lux_tenths=1000u};return true;}
bool photocell_sensor_latest(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){(void)now;*a=1000u;*v=0u;*age=0u;return true;}
bool photocell_sensor_latest_second(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){return photocell_sensor_latest(a,v,age,now);}
bool photocell_sensor_latest_third(uint16_t *a,uint32_t *v,uint32_t *age,uint32_t now){return photocell_sensor_latest(a,v,age,now);}
int main(int argc,char **argv){
 assert(argc==3);FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
 uint8_t *image=malloc((size_t)n);assert(image&&fread(image,1,(size_t)n,f)==(size_t)n);fclose(f);
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);memset(test_flash,255,PICO_FLASH_SIZE_BYTES);
 AbvmVm vm;assert(abvm_init(&vm,image,(size_t)n));
 f=fopen(argv[2],"rb");assert(f);fseek(f,0,SEEK_END);long n2=ftell(f);rewind(f);
 uint8_t *image2=malloc((size_t)n2);assert(image2&&fread(image2,1,(size_t)n2,f)==(size_t)n2);fclose(f);
 AbvmVm vm2;assert(abvm_init(&vm2,image2,(size_t)n2));
 assert(memcmp(vm.header.program_sha256,vm2.header.program_sha256,32)!=0);
 uint8_t binding[32], blank[32];memset(binding,0xa5,sizeof(binding));memcpy(blank,binding,sizeof(blank));
 assert(!calibration_store_program_binding(binding)&&memcmp(binding,blank,32)==0);
 assert(!guard_runtime_program_binding(binding)&&memcmp(binding,blank,32)==0);
 assert(!calibration_store_program_binding(NULL)&&!guard_runtime_program_binding(NULL));
 calibration_store_init(&vm);
 GuardBankCalibration base,base2;CalibrationBankCandidate out,untouched;
 memset(&out,0xa5,sizeof(out));untouched=out;
 assert(calibration_bank_candidate_preview(NULL)==CAL_CANDIDATE_BAD_ARGUMENT);
 assert(!guard_runtime_program_calibration(&base));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE&&memcmp(&out,&untouched,sizeof(out))==0);
 assert(guard_runtime_init(&vm));assert(guard_runtime_program_calibration(&base));
 CalibrationProfileDiagnostic diag, diag_untouched;
 memset(&diag,0xa5,sizeof(diag));diag_untouched=diag;
 assert(calibration_bank_profile_diagnostic(0,&diag)==CAL_CANDIDATE_BAD_ARGUMENT);
 assert(calibration_bank_profile_diagnostic(10,&diag)==CAL_CANDIDATE_BAD_ARGUMENT);
 assert(calibration_bank_profile_diagnostic(1,NULL)==CAL_CANDIDATE_BAD_ARGUMENT);
 assert(memcmp(&diag,&diag_untouched,sizeof(diag))==0);
 assert(calibration_bank_profile_diagnostic(2,&diag)==CAL_CANDIDATE_OK);
 assert(diag.shift==SHIFT_DAY&&diag.profile_id==2&&diag.dual==CAL_PROFILE_MISSING);
 assert(calibration_bank_profile_diagnostic(3,&diag)==CAL_CANDIDATE_OK);
 assert(diag.photocell[2]==CAL_PROFILE_MISSING);

 assert(!base.rows[1].dual_calibrated&&!base.rows[2].photocell_calibrated[2]);
 assert(!guard_runtime_program_calibration(NULL));
 /* Compare every descriptor profile's values and flags with live Guard before mutation. */
 for(uint8_t id=1;id<=9;id++){
  GuardBankCalibrationRow *r=&base.rows[id-1];uint32_t m,mt,dt;int32_t d;uint16_t c,t;bool valid;
  assert(guard_runtime_get_profile_pair_calibration(id,&m,&mt,&d,&dt));
  assert(m==r->mean_center_half_tenths&&mt==r->mean_tolerance_half_tenths&&d==r->difference_center_tenths&&dt==r->difference_tolerance_tenths);
  assert(guard_runtime_profile_pair_calibrated(id)==r->dual_calibrated);
  for(unsigned j=0;j<3;j++){
   bool ok=j==0?guard_runtime_get_profile_photocell_calibration(id,&c,&t,&valid):j==1?guard_runtime_get_profile_photocell2_calibration(id,&c,&t,&valid):guard_runtime_get_profile_photocell3_calibration(id,&c,&t,&valid);
   assert(ok&&c==r->photocell_center[j]&&t==r->photocell_tolerance[j]&&valid==r->photocell_calibrated[j]);
  }
 }
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK&&out.shift==SHIFT_DAY);
 assert(memcmp(&out.calibration,&base,sizeof(base))==0);
 /* Contaminate live Guard with distinct values: preview must use descriptor. */
 GuardBankCalibration other=base;other.rows[0].dual_calibrated=true;other.rows[0].mean_center_half_tenths=12345u;
 other.rows[0].photocell_calibrated[2]=true;other.rows[0].photocell_center[2]=2111u;
 assert(guard_runtime_replace_bank_calibration(&other));uint32_t ge1,ge2,be1,be2;
 assert(guard_runtime_calibration_epoch(&ge1)&&calibration_store_bank_epoch(&be1));
 assert(guard_runtime_program_calibration(&base2)&&memcmp(&base,&base2,sizeof(base))==0);
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK&&memcmp(&out.calibration,&base,sizeof(base))==0);
 assert(guard_runtime_calibration_epoch(&ge2)&&ge1==ge2&&calibration_store_bank_epoch(&be2)&&be1==be2);
 /* One complete saved pair and one photocell override only their channels. */
 uint32_t m[9]={500u},mt[9]={10u},dt[9]={20u};int32_t d[9]={40};uint16_t c[9]={3333u},t[9]={88u};
 assert(calibration_store_dual_light_sync(1u,m,mt,d,dt));assert(calibration_store_photocell_sync(1u,c,t));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK);
 GuardBankCalibration expected=base;expected.rows[0].dual_calibrated=true;expected.rows[0].mean_center_half_tenths=500u;
 expected.rows[0].mean_tolerance_half_tenths=10u;expected.rows[0].difference_center_tenths=40;expected.rows[0].difference_tolerance_tenths=20u;
 expected.rows[0].photocell_calibrated[0]=true;expected.rows[0].photocell_center[0]=3333u;expected.rows[0].photocell_tolerance[0]=88u;
 assert(memcmp(&out.calibration,&expected,sizeof(expected))==0);
 /* Partial builder retains independent good components and isolates defects. */
 CalibrationPartialBankCandidate partial, partial_untouched;
 assert(calibration_bank_candidate_partial_preview(NULL)==CAL_CANDIDATE_BAD_ARGUMENT);
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.bank.calibration.rows[0].mean_center_half_tenths==500u);
 assert(partial.bank.calibration.rows[0].photocell_center[0]==3333u);
 /* An orphan or invalid persisted component must not borrow program tolerance. */
 memset(&out,0xa5,sizeof(out));untouched=out;current.payload.dual_light_tolerance_mask=0u;
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_INCOMPLETE&&memcmp(&out,&untouched,sizeof(out))==0);
 assert(calibration_bank_profile_diagnostic(1,&diag)==CAL_CANDIDATE_OK&&diag.dual==CAL_PROFILE_INCOMPLETE);
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.profiles[0].dual==CAL_PROFILE_INCOMPLETE);
 assert(!partial.bank.calibration.rows[0].dual_calibrated);
 assert(partial.bank.calibration.rows[0].mean_center_half_tenths==0u);
 assert(partial.bank.calibration.rows[0].photocell_calibrated[0]);
 assert(partial.bank.calibration.rows[0].photocell_center[0]==3333u);
 current.payload.dual_light_tolerance_mask=1u;current.payload.dual_mean_tolerance_half_tenths[0]=0u;
 assert(calibration_bank_profile_diagnostic(1,&diag)==CAL_CANDIDATE_OK&&diag.dual==CAL_PROFILE_INVALID);
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_INVALID&&memcmp(&out,&untouched,sizeof(out))==0);
 current.payload.dual_mean_tolerance_half_tenths[0]=10u;
 /* A corrupt or orphaned channel in the last row fails atomically too. */
 current.payload.photocell3_center_mask|=(uint16_t)(1u<<8u);
 current.payload.photocell3_adc_center[8]=4096u;
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_INVALID&&memcmp(&out,&untouched,sizeof(out))==0);
 assert(calibration_bank_profile_diagnostic(1,&diag)==CAL_CANDIDATE_OK&&diag.dual==CAL_PROFILE_COMPLETE&&diag.photocell[0]==CAL_PROFILE_COMPLETE);
 assert(calibration_bank_profile_diagnostic(9,&diag)==CAL_CANDIDATE_OK&&diag.photocell[2]==CAL_PROFILE_INVALID);
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.profiles[8].photocell[2]==CAL_PROFILE_INVALID);
 assert(!partial.bank.calibration.rows[8].photocell_calibrated[2]);
 assert(partial.bank.calibration.rows[0].mean_center_half_tenths==500u);
 current.payload.photocell3_adc_center[8]=1234u;
 assert(calibration_bank_profile_diagnostic(9,&diag)==CAL_CANDIDATE_OK&&diag.photocell[2]==CAL_PROFILE_INCOMPLETE);
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_INCOMPLETE&&memcmp(&out,&untouched,sizeof(out))==0);
 current.payload.photocell3_center_mask&=(uint16_t)~(1u<<8u);
 /* Partial saved data does not borrow the day descriptor, channel by channel. */
 current.payload.photocell_center_mask |= (uint16_t)(1u<<8u);
 current.payload.photocell_adc_center[8]=1234u;
 assert(calibration_bank_profile_diagnostic(9,&diag)==CAL_CANDIDATE_OK&&diag.photocell[0]==CAL_PROFILE_INCOMPLETE);
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.profiles[8].photocell[0]==CAL_PROFILE_INCOMPLETE);
 assert(!partial.bank.calibration.rows[8].photocell_calibrated[0]);
 current.payload.photocell_center_mask &= (uint16_t)~(1u<<8u);
 current.payload.photocell2_center_mask |= (uint16_t)(1u<<8u);
 current.payload.photocell2_adc_center[8]=1234u;
 assert(calibration_bank_profile_diagnostic(9,&diag)==CAL_CANDIDATE_OK&&diag.photocell[1]==CAL_PROFILE_INCOMPLETE);
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.profiles[8].photocell[1]==CAL_PROFILE_INCOMPLETE);
 assert(!partial.bank.calibration.rows[8].photocell_calibrated[1]);
 current.payload.photocell2_center_mask &= (uint16_t)~(1u<<8u);
 /* Tolerance without a center is likewise not inherited. */
 current.payload.photocell3_tolerance_mask |= (uint16_t)(1u<<8u);
 current.payload.photocell3_adc_tolerance[8]=150u;
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.profiles[8].photocell[2]==CAL_PROFILE_INCOMPLETE);
 assert(!partial.bank.calibration.rows[8].photocell_calibrated[2]);
 current.payload.photocell3_tolerance_mask &= (uint16_t)~(1u<<8u);
 assert(!calibration_store_select_shift(SHIFT_GLOBAL));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE&&memcmp(&out,&untouched,sizeof(out))==0);
 assert(calibration_store_select_shift(SHIFT_NIGHT));assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK);
 assert(calibration_bank_profile_diagnostic(1,&diag)==CAL_CANDIDATE_OK&&diag.shift==SHIFT_NIGHT&&diag.dual==CAL_PROFILE_MISSING);
 for(unsigned j=0;j<3;j++)assert(diag.photocell[j]==CAL_PROFILE_MISSING);
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.bank.shift==SHIFT_NIGHT&&partial.profiles[0].dual==CAL_PROFILE_MISSING);
 for(unsigned i=0;i<9;i++){
  assert(!partial.bank.calibration.rows[i].dual_calibrated);
  assert(partial.bank.calibration.rows[i].mean_center_half_tenths==0u);
  for(unsigned j=0;j<3;j++)assert(!partial.bank.calibration.rows[i].photocell_calibrated[j]);
 }
 for(unsigned i=0;i<9;i++){assert(!out.calibration.rows[i].dual_calibrated);for(unsigned j=0;j<3;j++)assert(!out.calibration.rows[i].photocell_calibrated[j]);}
 /* Applying the empty candidate in this isolated host test clears the live day
  * Guard; it does not wire this diagnostic function into firmware operation. */
 assert(!calibration_bank_install_selected(SHIFT_DAY));
 assert(guard_runtime_start(0u));
 assert(!calibration_bank_install_selected(SHIFT_NIGHT));
 guard_runtime_stop();
 assert(calibration_bank_install_selected(SHIFT_NIGHT));
 for(uint8_t id=1;id<=9;id++)assert(!guard_runtime_profile_pair_calibrated(id));
 m[0]=9000u;assert(calibration_store_dual_light_sync(1u,m,mt,d,dt));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK&&out.calibration.rows[0].mean_center_half_tenths==9000u);
 for(unsigned j=0;j<3;j++)assert(!out.calibration.rows[0].photocell_calibrated[j]);
 assert(calibration_bank_profile_diagnostic(1,&diag)==CAL_CANDIDATE_OK&&diag.dual==CAL_PROFILE_COMPLETE);
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_OK);
 assert(partial.bank.calibration.rows[0].mean_center_half_tenths==9000u);
 assert(calibration_bank_install_selected(SHIFT_NIGHT));
 uint32_t live_m,live_mt,live_dt;int32_t live_d;
 assert(guard_runtime_get_profile_pair_calibration(1,&live_m,&live_mt,&live_d,&live_dt));
 assert(live_m==9000u&&guard_runtime_profile_pair_calibrated(1));
 for(unsigned j=0;j<3;j++)assert(diag.photocell[j]==CAL_PROFILE_MISSING);
 assert(calibration_store_select_shift(SHIFT_DAY));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK&&memcmp(&out.calibration,&expected,sizeof(expected))==0);
 assert(!guard_runtime_init(NULL));memset(&out,0xa5,sizeof(out));untouched=out;
 assert(!guard_runtime_program_calibration(&base2));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE&&memcmp(&out,&untouched,sizeof(out))==0);
 /* Real, separately compiled program B must not combine with store A. */
 assert(guard_runtime_init(&vm2));memset(&out,0xa5,sizeof(out));untouched=out;
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_PROGRAM_MISMATCH&&memcmp(&out,&untouched,sizeof(out))==0);
 memset(&partial,0xa5,sizeof(partial));partial_untouched=partial;
 assert(calibration_bank_candidate_partial_preview(&partial)==CAL_CANDIDATE_PROGRAM_MISMATCH);
 assert(memcmp(&partial,&partial_untouched,sizeof(partial))==0);
 memset(&diag,0xa5,sizeof(diag));diag_untouched=diag;
 assert(calibration_bank_profile_diagnostic(1,&diag)==CAL_CANDIDATE_PROGRAM_MISMATCH&&memcmp(&diag,&diag_untouched,sizeof(diag))==0);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_PROGRAM_MISMATCH&&memcmp(&out,&untouched,sizeof(out))==0);
 calibration_store_init(&vm2);assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK);
 assert(guard_runtime_init(&vm));memset(&out,0xa5,sizeof(out));untouched=out;
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_PROGRAM_MISMATCH&&memcmp(&out,&untouched,sizeof(out))==0);
 calibration_store_init(&vm);assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_OK);
 /* Missing digest must not count as a match, including two zero digests. */
 AbvmVm no_digest=vm;memset(no_digest.header.program_sha256,0,32);
 calibration_store_init(&no_digest);assert(guard_runtime_init(&no_digest));
 memset(&out,0xa5,sizeof(out));untouched=out;
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE&&memcmp(&out,&untouched,sizeof(out))==0);
 assert(!calibration_store_program_binding(binding)&&!guard_runtime_program_binding(binding));
 calibration_store_init(NULL);assert(!calibration_store_program_binding(binding));
 assert(guard_runtime_init(&vm));assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE);
 calibration_store_init(&vm);assert(!guard_runtime_init(NULL));
 assert(!guard_runtime_program_binding(binding));
 assert(calibration_bank_candidate_preview(&out)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE&&memcmp(&out,&untouched,sizeof(out))==0);
 free(test_flash);free(image);free(image2);puts("day descriptor, isolated night and program binding preview passed");return 0;
}
