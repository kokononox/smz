/* Include the production store to inject corrupted in-memory payloads that the
 * normal validated writers cannot create. No test-only access ships in firmware. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../pico/calibration_store.c"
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
 m=77u;d=88u;assert(calibration_store_dual_tolerance_status(1,&m,&d)==CAL_TOLERANCE_ABSENT&&m==77u&&d==88u);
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
