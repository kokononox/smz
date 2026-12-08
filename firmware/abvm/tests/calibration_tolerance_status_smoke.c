/* Include the production store to inject corrupted in-memory payloads that the
 * normal validated writers cannot create. No test-only access ships in firmware. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../pico/calibration_store.c"
#include "calibration_bank_candidate.h"
uint8_t *test_flash;
uint32_t save_and_disable_interrupts(void){return 0u;}
void restore_interrupts(uint32_t n){(void)n;}
void flash_range_erase(uint32_t off,size_t n){memset(test_flash+off,255,n);}
void flash_range_program(uint32_t off,const uint8_t *p,size_t n){memcpy(test_flash+off,p,n);}
int main(int argc,char **argv){
 assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
 uint8_t *image=malloc((size_t)n);assert(image&&fread(image,1,(size_t)n,f)==(size_t)n);fclose(f);
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);memset(test_flash,255,PICO_FLASH_SIZE_BYTES);
 AbvmVm vm;assert(abvm_init(&vm,image,(size_t)n));calibration_store_init(&vm);
 uint32_t m=77u,d=88u;uint16_t t=99u;
 assert(calibration_store_dual_tolerance_status(0,&m,&d)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_dual_tolerance_status(10,&m,&d)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_dual_tolerance_status(1,NULL,&d)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_dual_tolerance_status(1,&m,NULL)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_ABSENT&&m==77u&&d==88u);
 for(uint8_t ch=1;ch<=3;ch++)assert(calibration_store_photocell_tolerance_status(1,ch,&t)==CAL_TOLERANCE_ABSENT&&t==99u);
 assert(calibration_store_photocell_tolerance_status(0,1,&t)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_photocell_tolerance_status(10,1,&t)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_photocell_tolerance_status(1,0,&t)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_photocell_tolerance_status(1,4,&t)==CAL_TOLERANCE_BAD_ARGUMENT);
 assert(calibration_store_photocell_tolerance_status(1,1,NULL)==CAL_TOLERANCE_BAD_ARGUMENT);
 /* Inject present-but-invalid values, including distinct endpoints and all channels. */
 current.payload.dual_light_tolerance_mask=1u;
 current.payload.dual_mean_tolerance_half_tenths[0]=0u;current.payload.dual_difference_tolerance_tenths[0]=1u;
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_INVALID&&m==77u&&d==88u);
 current.payload.dual_mean_tolerance_half_tenths[0]=20000001u;
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_INVALID);
 current.payload.dual_mean_tolerance_half_tenths[0]=20000000u;current.payload.dual_difference_tolerance_tenths[0]=0u;
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_INVALID);
 current.payload.dual_difference_tolerance_tenths[0]=10000001u;
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_INVALID);
 current.payload.dual_difference_tolerance_tenths[0]=10000000u;
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_VALID&&m==20000000u&&d==10000000u);
 uint16_t *masks[]={&current.payload.photocell_tolerance_mask,&current.payload.photocell2_tolerance_mask,&current.payload.photocell3_tolerance_mask};
 uint16_t *values[]={current.payload.photocell_adc_tolerance,current.payload.photocell2_adc_tolerance,current.payload.photocell3_adc_tolerance};
 for(uint8_t i=0;i<3;i++){
  *masks[i]=1u;values[i][0]=0u;t=99u;
  assert(calibration_store_photocell_tolerance_status(1,i+1,&t)==CAL_TOLERANCE_INVALID&&t==99u);
  values[i][0]=4096u;assert(calibration_store_photocell_tolerance_status(1,i+1,&t)==CAL_TOLERANCE_INVALID&&t==99u);
  values[i][0]=4095u;assert(calibration_store_photocell_tolerance_status(1,i+1,&t)==CAL_TOLERANCE_VALID&&t==4095u);
  values[i][0]=1u;assert(calibration_store_photocell_tolerance_status(1,i+1,&t)==CAL_TOLERANCE_VALID&&t==1u);
 }
 /* Selection uses the currently selected store bank; no Guard is consulted. */
 assert(calibration_store_select_shift(SHIFT_NIGHT));m=77u;d=88u;t=99u;
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_ABSENT&&m==77u&&d==88u);
 for(uint8_t ch=1;ch<=3;ch++)assert(calibration_store_photocell_tolerance_status(1,ch,&t)==CAL_TOLERANCE_ABSENT&&t==99u);
 assert(calibration_store_select_shift(SHIFT_DAY));
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_VALID&&m==20000000u);
 for(uint8_t ch=1;ch<=3;ch++)assert(calibration_store_photocell_tolerance_status(1,ch,&t)==CAL_TOLERANCE_VALID&&t==1u);
 /* A clear mask is absent even when stale raw bytes are invalid. */
 current.payload.photocell_tolerance_mask=0u;current.payload.photocell_adc_tolerance[0]=0u;t=99u;
 assert(calibration_store_photocell_tolerance_status(1,1,&t)==CAL_TOLERANCE_ABSENT&&t==99u);
 /* Candidate uses only complete pairs from the selected bank, does not touch
  * its output on failure, and never guesses program/other-bank fallback. */
 calibration_store_init(&vm);
 CalibrationBankCandidate candidate,untouched;memset(&candidate,0xa5,sizeof(candidate));untouched=candidate;
 assert(calibration_bank_candidate_read(NULL)==CAL_CANDIDATE_BAD_ARGUMENT);
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_OK);
 assert(candidate.shift==SHIFT_DAY&&!candidate.calibration.rows[0].dual_calibrated);
 uint32_t means[9]={500u},mts[9]={10u},dts[9]={20u};int32_t diffs[9]={40};
 uint16_t centers[9]={1000u},tols[9]={150u};
 assert(calibration_store_dual_light_sync(1u,means,mts,diffs,dts));
 assert(calibration_store_photocell_triple_sync(1u,centers,tols,centers,tols,centers,tols));
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_OK);
 assert(candidate.calibration.rows[0].dual_calibrated&&candidate.calibration.rows[0].mean_center_half_tenths==500u);
 for(uint8_t j=0;j<3;j++)assert(candidate.calibration.rows[0].photocell_calibrated[j]&&candidate.calibration.rows[0].photocell_center[j]==1000u);
 assert(!candidate.calibration.rows[1].dual_calibrated);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_OK&&candidate.shift==SHIFT_NIGHT);
 assert(!candidate.calibration.rows[0].dual_calibrated&&!candidate.calibration.rows[0].photocell_calibrated[0]);
 assert(calibration_store_select_shift(SHIFT_DAY));
 /* Failure at the last row must not leak earlier valid rows into the output. */
 current.payload.photocell3_center_mask|=(uint16_t)(1u<<8u);
 current.payload.photocell3_adc_center[8]=4096u;
 memset(&candidate,0xa5,sizeof(candidate));untouched=candidate;
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_INVALID&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 current.payload.photocell3_center_mask&=(uint16_t)~(1u<<8u);
 calibration_bank_epoch.exhausted=true;
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 calibration_bank_epoch.exhausted=false;
 current.payload.dual_light_tolerance_mask=0u;
 memset(&candidate,0xa5,sizeof(candidate));untouched=candidate;
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_INCOMPLETE&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 current.payload.dual_light_tolerance_mask=1u;current.payload.dual_mean_tolerance_half_tenths[0]=0u;
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_INVALID&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 current.payload.dual_mean_tolerance_half_tenths[0]=10u;current.payload.photocell2_adc_center[0]=4096u;
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_INVALID&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 current.payload.photocell2_adc_center[0]=1000u;current.payload.photocell3_center_mask=0u;
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_INCOMPLETE&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 assert(!calibration_store_select_shift(SHIFT_GLOBAL));
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_CONTEXT_UNAVAILABLE&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 /* Center-status limits, masks, and invalid arguments: no outputs on error. */
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);calibration_store_init(&vm);uint32_t cm=77u;int32_t cd=88;uint16_t pc=99u;
 assert(calibration_store_dual_center_status(0,&cm,&cd)==CAL_CENTER_BAD_ARGUMENT);
 assert(calibration_store_dual_center_status(10,&cm,&cd)==CAL_CENTER_BAD_ARGUMENT);
 assert(calibration_store_dual_center_status(1,NULL,&cd)==CAL_CENTER_BAD_ARGUMENT);
 assert(calibration_store_dual_center_status(1,&cm,NULL)==CAL_CENTER_BAD_ARGUMENT);
 assert(calibration_store_dual_center_status(1,&cm,&cd)==CAL_CENTER_ABSENT&&cm==77u&&cd==88);
 current.payload.dual_light_center_mask=1u;current.payload.dual_mean_center_half_tenths[0]=20000001u;
 assert(calibration_store_dual_center_status(1,&cm,&cd)==CAL_CENTER_INVALID&&cm==77u&&cd==88);
 current.payload.dual_mean_center_half_tenths[0]=20000000u;current.payload.dual_difference_center_tenths[0]=-10000001;
 assert(calibration_store_dual_center_status(1,&cm,&cd)==CAL_CENTER_INVALID);
 current.payload.dual_difference_center_tenths[0]=10000001;
 assert(calibration_store_dual_center_status(1,&cm,&cd)==CAL_CENTER_INVALID);
 current.payload.dual_difference_center_tenths[0]=-10000000;
 assert(calibration_store_dual_center_status(1,&cm,&cd)==CAL_CENTER_VALID&&cm==20000000u&&cd==-10000000);
 assert(calibration_store_photocell_center_status(0,1,&pc)==CAL_CENTER_BAD_ARGUMENT);
 assert(calibration_store_photocell_center_status(1,0,&pc)==CAL_CENTER_BAD_ARGUMENT);
 assert(calibration_store_photocell_center_status(1,4,&pc)==CAL_CENTER_BAD_ARGUMENT);
 assert(calibration_store_photocell_center_status(1,1,NULL)==CAL_CENTER_BAD_ARGUMENT);
 uint16_t *center_masks[]={&current.payload.photocell_center_mask,&current.payload.photocell2_center_mask,&current.payload.photocell3_center_mask};
 uint16_t *center_values[]={current.payload.photocell_adc_center,current.payload.photocell2_adc_center,current.payload.photocell3_adc_center};
 for(uint8_t i=0;i<3;i++){
  *center_masks[i]=0u;pc=99u;
  assert(calibration_store_photocell_center_status(1,i+1,&pc)==CAL_CENTER_ABSENT&&pc==99u);
  *center_masks[i]=1u;center_values[i][0]=4096u;
  assert(calibration_store_photocell_center_status(1,i+1,&pc)==CAL_CENTER_INVALID&&pc==99u);
  center_values[i][0]=0u;assert(calibration_store_photocell_center_status(1,i+1,&pc)==CAL_CENTER_VALID&&pc==0u);
  center_values[i][0]=4095u;assert(calibration_store_photocell_center_status(1,i+1,&pc)==CAL_CENTER_VALID&&pc==4095u);
 }
 /* A real v9 record migrates paired centers, but missing tolerance remains
  * ABSENT. This classification alone does not establish fallback eligibility. */
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);
 LegacyCalibrationRecordV9 old={0};old.magic=CAL_MAGIC;old.version=9u;old.size=sizeof(old.payload);old.sequence=3u;
 memcpy(old.payload.binding,vm.header.program_sha256,32u);
 old.payload.dual_light_center_mask=1u;old.payload.dual_mean_center_half_tenths[0]=500u;
 old.payload.dual_difference_center_tenths[0]=40;
 uint8_t bytes[sizeof(old.sequence)+sizeof(old.payload)];
 memcpy(bytes,&old.sequence,sizeof(old.sequence));memcpy(bytes+sizeof(old.sequence),&old.payload,sizeof(old.payload));
 old.crc32=crc32_bytes(bytes,sizeof(bytes));memcpy(test_flash+CAL_OFFSET_A,&old,sizeof(old));
 calibration_store_init(&vm);uint32_t center=0;int32_t diff=0;
 assert(calibration_store_dual_light_get(1,&center,&diff)&&center==500u&&diff==40);
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_INCOMPLETE&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 m=77u;d=88u;assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_ABSENT&&m==77u&&d==88u);
 /* Saving migrated v9 to v14 does not store version-of-origin provenance. */
 assert(persist());calibration_store_init(&vm);
 assert(calibration_store_dual_light_get(1,&center,&diff)&&center==500u&&diff==40);
 assert(calibration_bank_candidate_read(&candidate)==CAL_CANDIDATE_INCOMPLETE&&memcmp(&candidate,&untouched,sizeof(candidate))==0);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_ABSENT);
 assert(!calibration_store_dual_light_get(1,&center,&diff));
 /* A checksum-valid v14 record may still contain invalid tolerance data. */
 memset(test_flash,255,PICO_FLASH_SIZE_BYTES);CalibrationRecord record={0};
 record.magic=CAL_MAGIC;record.version=CAL_VERSION;record.size=sizeof(record.payload);record.sequence=4u;
 memcpy(record.payload.binding,vm.header.program_sha256,32u);
 record.payload.day_bank.dual_light_tolerance_mask=1u;
 record.payload.day_bank.dual_mean_tolerance_half_tenths[0]=0u;
 record.payload.day_bank.dual_difference_tolerance_tenths[0]=1u;
 record.payload.day_bank.photocell3_tolerance_mask=1u;
 record.payload.day_bank.photocell3_adc_tolerance[0]=4096u;
 record.crc32=record_crc(&record);memcpy(test_flash+CAL_OFFSET_A,&record,sizeof(record));
 calibration_store_init(&vm);m=77u;d=88u;t=99u;
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_INVALID&&m==77u&&d==88u);
 assert(calibration_store_photocell_tolerance_status(1,3,&t)==CAL_TOLERANCE_INVALID&&t==99u);
 assert(calibration_store_select_shift(SHIFT_NIGHT));
 assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_ABSENT);
 free(test_flash);free(image);puts("tolerance classification passed");return 0;
}
