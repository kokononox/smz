#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "calibration_runtime.h"
#include "calibration_store.h"
#include "guard_runtime.h"
#include "light_sensor.h"
static uint32_t lo[9]={70,120,170,390,490,590,690,790,890};
static uint32_t hi[9]={130,180,230,410,510,610,710,810,910};
static uint32_t base_lo[9],base_hi[9];
static uint32_t centers[9]={100,150,200,400,500,600,700,800,900};
static uint16_t saved_mask,margin=30;static uint32_t sample_center=100;
static bool base_available,ready,fail_save,dual_sensor_enabled;
static bool pair_result;
static uint32_t pair_sample_mean=2050u;
static int32_t pair_sample_difference=110;
static uint32_t pair_mean[9]={2000,4000,6000,8000,10000,12000,14000,16000,18000};
static uint32_t pair_mean_tolerance[9]={40,40,40,40,40,40,40,40,40};
static int32_t pair_difference[9]={100,200,300,400,500,600,700,800,900};
static uint32_t pair_difference_tolerance[9]={20,20,20,20,20,20,20,20,20};
static uint16_t pair_saved_mask,pair_tolerance_saved_mask,pair_calibrated_mask;
static uint16_t photocell_saved_center_mask,photocell_saved_tolerance_mask;
static uint16_t photocell_runtime_mask;
static uint16_t photocell2_saved_center_mask,photocell2_saved_tolerance_mask;
static uint16_t photocell2_runtime_mask;
static uint16_t photocell3_saved_center_mask,photocell3_saved_tolerance_mask;
static uint16_t photocell3_runtime_mask;
static uint16_t photocell_centers[9],photocell_tolerances[9]=
 {150,150,150,150,150,150,150,150,150};
static uint16_t photocell2_centers[9],photocell2_tolerances[9]=
 {150,150,150,150,150,150,150,150,150};
static uint16_t photocell3_centers[9],photocell3_tolerances[9]=
 {150,150,150,150,150,150,150,150,150};
static uint16_t stored_photocell_centers[9],stored_photocell_tolerances[9];
static uint16_t stored_photocell2_centers[9],stored_photocell2_tolerances[9];
static uint16_t stored_photocell3_centers[9],stored_photocell3_tolerances[9];
static uint16_t photocell_capture_center=187u;
static uint16_t photocell2_capture_center=287u;
static uint16_t photocell3_capture_center=387u;
static bool fail_photo_capture=false,fail_photo_save=false;
static bool photocell_enabled,triple_photocell_enabled,photocell_capture_active;
static bool photocell_live_available,photocell_pair_unique;
static uint16_t photocell_live1,photocell_live2,photocell_live3;
static uint32_t photocell_live_age1,photocell_live_age2,photocell_live_age3;
static uint8_t unique_primary_result=1u,unique_secondary_result=1u;
static uint32_t pair_saved_mean[9];
static uint32_t pair_saved_mean_tolerance[9];
static int32_t pair_saved_difference[9];
static uint32_t pair_saved_difference_tolerance[9];
static bool guard_running,guard_paused_state,live_pair_available;
static uint8_t active_profile;
static LightSensorSnapshot live_pair;
void calibration_store_init(const AbvmVm *vm){(void)vm;}
bool calibration_store_light_get(uint8_t id,uint32_t *l,uint32_t *h){
 if(!base_available||id<1u||id>9u||!l||!h)return false;
 *l=base_lo[id-1u];*h=base_hi[id-1u];return true;
}
uint16_t calibration_store_light_tolerance(void){return margin;}
bool calibration_store_light_center(uint8_t id,uint32_t *c){
 if(id<1u||id>9u||!c)return false;
 *c=centers[id-1u];return true;
}
bool calibration_store_light_sync(uint16_t m,const uint32_t l[9],const uint32_t h[9],const uint32_t c[9],uint16_t t){
 if(fail_save)return false;
 saved_mask=m;margin=t;base_available=true;
 for(int i=0;i<9;i++)if(m&(1u<<i)){base_lo[i]=l[i];base_hi[i]=h[i];centers[i]=c[i];}
 return true;
}
bool calibration_store_dual_light_get(uint8_t id,uint32_t *m,int32_t *d){
 if(id<1u||id>9u||!m||!d||!(pair_saved_mask&(1u<<(id-1u))))return false;
 *m=pair_saved_mean[id-1u];*d=pair_saved_difference[id-1u];return true;
}
bool calibration_store_dual_light_tolerance_get(uint8_t id,uint32_t *mt,uint32_t *dt){
 if(id<1u||id>9u||!mt||!dt||!(pair_tolerance_saved_mask&(1u<<(id-1u))))return false;
 *mt=pair_saved_mean_tolerance[id-1u];*dt=pair_saved_difference_tolerance[id-1u];return true;
}
bool calibration_store_dual_light_sync(uint16_t mask,const uint32_t m[9],
 const uint32_t mt[9],const int32_t d[9],const uint32_t dt[9]){
 if(fail_save)return false;
 for(int i=0;i<9;i++)if(mask&(1u<<i)){
  pair_saved_mean[i]=m[i];pair_saved_mean_tolerance[i]=mt[i];
  pair_saved_difference[i]=d[i];pair_saved_difference_tolerance[i]=dt[i];
 }
 pair_saved_mask|=mask;pair_tolerance_saved_mask|=mask;return true;
}
bool calibration_store_photocell_center_get(uint8_t id,uint16_t *center){
 if(id<1u||id>9u||!center||
    !(photocell_saved_center_mask&(uint16_t)(1u<<(id-1u))))return false;
 *center=stored_photocell_centers[id-1u];return true;
}
bool calibration_store_photocell_tolerance_get(uint8_t id,uint16_t *tolerance){
 if(id<1u||id>9u||!tolerance||
    !(photocell_saved_tolerance_mask&(uint16_t)(1u<<(id-1u))))return false;
 *tolerance=stored_photocell_tolerances[id-1u];return true;
}
bool calibration_store_photocell2_center_get(uint8_t id,uint16_t *center){
 if(id<1u||id>9u||!center||
    !(photocell2_saved_center_mask&(uint16_t)(1u<<(id-1u))))return false;
 *center=stored_photocell2_centers[id-1u];return true;
}
bool calibration_store_photocell2_tolerance_get(uint8_t id,uint16_t *tolerance){
 if(id<1u||id>9u||!tolerance||
    !(photocell2_saved_tolerance_mask&(uint16_t)(1u<<(id-1u))))return false;
 *tolerance=stored_photocell2_tolerances[id-1u];return true;
}
bool calibration_store_photocell3_center_get(uint8_t id,uint16_t *center){
 if(id<1u||id>9u||!center||
    !(photocell3_saved_center_mask&(uint16_t)(1u<<(id-1u))))return false;
 *center=stored_photocell3_centers[id-1u];return true;
}
bool calibration_store_photocell3_tolerance_get(uint8_t id,uint16_t *tolerance){
 if(id<1u||id>9u||!tolerance||
    !(photocell3_saved_tolerance_mask&(uint16_t)(1u<<(id-1u))))return false;
 *tolerance=stored_photocell3_tolerances[id-1u];return true;
}
bool calibration_store_photocell_sync(uint16_t mask,const uint16_t centers[9],
 const uint16_t tolerances[9]){
 if(fail_save)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  stored_photocell_centers[i]=centers[i];
  stored_photocell_tolerances[i]=tolerances[i];
 }
 photocell_saved_center_mask|=mask;photocell_saved_tolerance_mask|=mask;
 return true;
}
bool calibration_store_photocell_pair_sync(uint16_t mask,
 const uint16_t centers[9],const uint16_t tolerances[9],
 const uint16_t centers2[9],const uint16_t tolerances2[9]){
 if(fail_save||!centers||!tolerances||!centers2||!tolerances2)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  stored_photocell_centers[i]=centers[i];
  stored_photocell_tolerances[i]=tolerances[i];
  stored_photocell2_centers[i]=centers2[i];
  stored_photocell2_tolerances[i]=tolerances2[i];
 }
 photocell_saved_center_mask|=mask;
 photocell_saved_tolerance_mask|=mask;
 photocell2_saved_center_mask|=mask;
 photocell2_saved_tolerance_mask|=mask;
 return true;
}
bool calibration_store_photocell_triple_sync(uint16_t mask,
 const uint16_t c1[9],const uint16_t t1[9],const uint16_t c2[9],
 const uint16_t t2[9],const uint16_t c3[9],const uint16_t t3[9]){
 if(fail_save||fail_photo_save||!c1||!t1||!c2||!t2||!c3||!t3)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  stored_photocell_centers[i]=c1[i];stored_photocell_tolerances[i]=t1[i];
  stored_photocell2_centers[i]=c2[i];stored_photocell2_tolerances[i]=t2[i];
  stored_photocell3_centers[i]=c3[i];stored_photocell3_tolerances[i]=t3[i];
 }
 photocell_saved_center_mask|=mask;photocell_saved_tolerance_mask|=mask;
 photocell2_saved_center_mask|=mask;photocell2_saved_tolerance_mask|=mask;
 photocell3_saved_center_mask|=mask;photocell3_saved_tolerance_mask|=mask;
 return true;
}
bool calibration_store_dual_light_triple_sync(uint16_t mask,
 const uint32_t means[9],const uint32_t mean_tolerances[9],
 const int32_t differences[9],const uint32_t difference_tolerances[9],
 const uint16_t centers1[9],const uint16_t tolerances1[9],
 uint16_t calibrated1_mask,const uint16_t centers2[9],
 const uint16_t tolerances2[9],uint16_t calibrated2_mask,
 const uint16_t centers3[9],const uint16_t tolerances3[9],
 uint16_t calibrated3_mask){
 if(fail_save||!means||!mean_tolerances||!differences||
    !difference_tolerances||!centers1||!tolerances1||!centers2||
    !tolerances2||!centers3||!tolerances3)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  pair_saved_mean[i]=means[i];
  pair_saved_mean_tolerance[i]=mean_tolerances[i];
  pair_saved_difference[i]=differences[i];
  pair_saved_difference_tolerance[i]=difference_tolerances[i];
  if(calibrated1_mask&(uint16_t)(1u<<i)){
   stored_photocell_centers[i]=centers1[i];
   photocell_saved_center_mask|=(uint16_t)(1u<<i);
  }
  stored_photocell_tolerances[i]=tolerances1[i];
  photocell_saved_tolerance_mask|=(uint16_t)(1u<<i);
  if(calibrated2_mask&(uint16_t)(1u<<i)){
   stored_photocell2_centers[i]=centers2[i];
   photocell2_saved_center_mask|=(uint16_t)(1u<<i);
  }
  stored_photocell2_tolerances[i]=tolerances2[i];
  photocell2_saved_tolerance_mask|=(uint16_t)(1u<<i);
  if(calibrated3_mask&(uint16_t)(1u<<i)){
   stored_photocell3_centers[i]=centers3[i];
   photocell3_saved_center_mask|=(uint16_t)(1u<<i);
  }
  stored_photocell3_tolerances[i]=tolerances3[i];
  photocell3_saved_tolerance_mask|=(uint16_t)(1u<<i);
 }
 pair_saved_mask|=mask;
 pair_tolerance_saved_mask|=mask;
 return true;
}
bool guard_runtime_get_profile_range(uint8_t id,uint32_t *l,uint32_t *h){
 if(id<1u||id>9u)return false;
 *l=lo[id-1u];*h=hi[id-1u];return true;
}
bool guard_runtime_set_profile_range(uint8_t id,uint32_t l,uint32_t h){
 if(id<1u||id>9u)return false;
 lo[id-1u]=l;hi[id-1u]=h;return true;
}
bool guard_runtime_dual_sensor_enabled(void){return dual_sensor_enabled;}
bool guard_runtime_photocell_enabled(void){return photocell_enabled;}
bool guard_runtime_triple_photocell_enabled(void){
 return photocell_enabled&&triple_photocell_enabled;
}
bool guard_runtime_get_profile_photocell_calibration(uint8_t id,
 uint16_t *center,uint16_t *tolerance,bool *calibrated){
 if(!photocell_enabled||id<1u||id>9u||!center||!tolerance||!calibrated)
  return false;
 *center=photocell_centers[id-1u];
 *tolerance=photocell_tolerances[id-1u];
 *calibrated=(photocell_runtime_mask&(uint16_t)(1u<<(id-1u)))!=0u;
 return true;
}
bool guard_runtime_get_profile_photocell2_calibration(uint8_t id,
 uint16_t *center,uint16_t *tolerance,bool *calibrated){
 if(!photocell_enabled||id<1u||id>9u||!center||!tolerance||!calibrated)
  return false;
 *center=photocell2_centers[id-1u];
 *tolerance=photocell2_tolerances[id-1u];
 *calibrated=(photocell2_runtime_mask&(uint16_t)(1u<<(id-1u)))!=0u;
 return true;
}
bool guard_runtime_get_profile_photocell3_calibration(uint8_t id,
 uint16_t *center,uint16_t *tolerance,bool *calibrated){
 if(!photocell_enabled||id<1u||id>9u||!center||!tolerance||!calibrated)
  return false;
 *center=photocell3_centers[id-1u];
 *tolerance=photocell3_tolerances[id-1u];
 *calibrated=(photocell3_runtime_mask&(uint16_t)(1u<<(id-1u)))!=0u;
 return true;
}
bool guard_runtime_set_profile_photocell_triple_calibrations_mask(
 uint16_t mask,const uint16_t centers1[9],const uint16_t tolerances1[9],
 uint16_t calibrated1_mask,const uint16_t centers2[9],
 const uint16_t tolerances2[9],uint16_t calibrated2_mask,
 const uint16_t centers3[9],const uint16_t tolerances3[9],
 uint16_t calibrated3_mask){
 if(!guard_runtime_triple_photocell_enabled()||!mask||
    (mask&~0x1ffu)||!centers1||!tolerances1||!centers2||!tolerances2||
    !centers3||!tolerances3)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  photocell_centers[i]=centers1[i];photocell_tolerances[i]=tolerances1[i];
  photocell2_centers[i]=centers2[i];photocell2_tolerances[i]=tolerances2[i];
  photocell3_centers[i]=centers3[i];photocell3_tolerances[i]=tolerances3[i];
 }
 photocell_runtime_mask=(uint16_t)((photocell_runtime_mask&~mask)|
                                    calibrated1_mask);
 photocell2_runtime_mask=(uint16_t)((photocell2_runtime_mask&~mask)|
                                     calibrated2_mask);
 photocell3_runtime_mask=(uint16_t)((photocell3_runtime_mask&~mask)|
                                     calibrated3_mask);
 return true;
}
uint8_t guard_runtime_unique_primary_profile(uint32_t lux){
 (void)lux;return unique_primary_result;
}
uint8_t guard_runtime_unique_secondary_profile(uint32_t lux){
 (void)lux;return unique_secondary_result;
}
bool guard_runtime_profile_matches_photocells(uint8_t id,uint16_t first,
 uint16_t second){
 (void)first;(void)second;
 return photocell_pair_unique&&id==active_profile;
}
bool guard_runtime_profile_matches_photocell_channel(uint8_t id,
 uint8_t channel,uint16_t adc){
 if(!guard_runtime_triple_photocell_enabled()||id<1u||id>9u||channel>2u)
  return false;
 uint16_t center=channel==0u?photocell_centers[id-1u]:
  channel==1u?photocell2_centers[id-1u]:photocell3_centers[id-1u];
 uint16_t tolerance=channel==0u?photocell_tolerances[id-1u]:
  channel==1u?photocell2_tolerances[id-1u]:photocell3_tolerances[id-1u];
 uint16_t mask=channel==0u?photocell_runtime_mask:
  channel==1u?photocell2_runtime_mask:photocell3_runtime_mask;
 uint16_t low=center>tolerance?(uint16_t)(center-tolerance):0u;
 uint32_t high=(uint32_t)center+tolerance;
 if(high>4095u)high=4095u;
 return (mask&(uint16_t)(1u<<(id-1u)))&&
  adc>=low&&adc<=high;
}
bool guard_runtime_set_profile_photocell_centers_mask(uint16_t mask,
 const uint16_t centers[9]){
 if(!photocell_enabled||!mask||(mask&~0x1ffu)||!centers)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i))
  photocell_centers[i]=centers[i];
 photocell_runtime_mask|=mask;return true;
}
bool guard_runtime_set_profile_photocell_tolerances_mask(uint16_t mask,
 const uint16_t tolerances[9]){
 if(!photocell_enabled||!mask||(mask&~0x1ffu)||!tolerances)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i))
  photocell_tolerances[i]=tolerances[i];
 return true;
}
bool guard_runtime_set_profile_photocell2_calibrations_mask(uint16_t mask,
 const uint16_t centers[9],const uint16_t tolerances[9]){
 if(!photocell_enabled||!mask||(mask&~0x1ffu)||!centers||!tolerances)
  return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  photocell2_centers[i]=centers[i];
  photocell2_tolerances[i]=tolerances[i];
 }
 photocell2_runtime_mask|=mask;return true;
}
bool guard_runtime_set_profile_photocell_pair_calibrations_mask(uint16_t mask,
 const uint16_t centers1[9],const uint16_t tolerances1[9],
 const uint16_t centers2[9],const uint16_t tolerances2[9]){
 if(!photocell_enabled||!mask||(mask&~0x1ffu)||!centers1||!tolerances1||
    !centers2||!tolerances2)return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  photocell_centers[i]=centers1[i];photocell_tolerances[i]=tolerances1[i];
  photocell2_centers[i]=centers2[i];photocell2_tolerances[i]=tolerances2[i];
 }
 photocell_runtime_mask|=mask;photocell2_runtime_mask|=mask;return true;
}
bool guard_runtime_running(void){return guard_running;}
bool guard_runtime_paused(void){return guard_paused_state;}
uint8_t guard_runtime_active_profile(void){return active_profile;}
uint16_t guard_runtime_dual_calibration_mask(void){
 return dual_sensor_enabled?pair_calibrated_mask:0u;
}
bool guard_runtime_profile_pair_calibrated(uint8_t id){
 return dual_sensor_enabled&&id>=1u&&id<=9u&&
        (pair_calibrated_mask&(uint16_t)(1u<<(id-1u)))!=0u;
}
bool guard_runtime_get_profile_pair_calibration(uint8_t id,uint32_t *m,uint32_t *mt,
                                                int32_t *d,uint32_t *dt){
 if(!dual_sensor_enabled||id<1u||id>9u||!m||!mt||!d||!dt)return false;
 *m=pair_mean[id-1u];*mt=pair_mean_tolerance[id-1u];
 *d=pair_difference[id-1u];*dt=pair_difference_tolerance[id-1u];return true;
}
bool guard_runtime_validate_profile_pair_centers_mask(uint16_t mask,
 const uint32_t means[9],const int32_t differences[9]){
 return guard_runtime_validate_profile_pair_calibrations_mask(mask,means,
  pair_mean_tolerance,differences,pair_difference_tolerance);
}
bool guard_runtime_validate_profile_pair_calibration_values_mask(uint16_t mask,
 const uint32_t means[9],const uint32_t mean_tolerances[9],
 const int32_t differences[9],const uint32_t difference_tolerances[9]){
 if(!dual_sensor_enabled||!means||!mean_tolerances||!differences||
    !difference_tolerances||(mask&~0x1ffu))return false;
 for(int i=0;i<9;i++)
  if(means[i]>20000000u||differences[i]<-10000000||
     differences[i]>10000000||!mean_tolerances[i]||
     mean_tolerances[i]>20000000u||!difference_tolerances[i]||
     difference_tolerances[i]>10000000u)return false;
 return true;
}
bool guard_runtime_validate_profile_pair_calibrations_mask(uint16_t mask,
 const uint32_t means[9],const uint32_t mean_tolerances[9],
 const int32_t differences[9],const uint32_t difference_tolerances[9]){
 if(!dual_sensor_enabled||!means||!mean_tolerances||!differences||
    !difference_tolerances||(mask&~0x1ffu))return false;
 for(int i=0;i<9;i++)if(mask&(uint16_t)(1u<<i)){
  if(means[i]>20000000u||differences[i]<-10000000||differences[i]>10000000)
   return false;
  for(int j=i+1;j<9;j++)if(mask&(uint16_t)(1u<<j)){
   uint32_t dm=means[i]>means[j]?means[i]-means[j]:means[j]-means[i];
   int64_t raw=(int64_t)differences[i]-differences[j];
   uint32_t dd=(uint32_t)(raw<0?-raw:raw);
   if(dm<=mean_tolerances[i]+mean_tolerances[j]+20u&&
      dd<=difference_tolerances[i]+difference_tolerances[j]+10u)
    return false;
  }
 }
 return true;
}
bool guard_runtime_validate_profile_pair_centers(const uint32_t means[9],
                                                  const int32_t differences[9]){
 return guard_runtime_validate_profile_pair_centers_mask(0x1ffu,means,differences);
}
bool guard_runtime_set_profile_pair_centers_mask(uint16_t update_mask,
 const uint32_t means[9],const int32_t differences[9]){
 return guard_runtime_set_profile_pair_calibrations_mask(update_mask,means,
  pair_mean_tolerance,differences,pair_difference_tolerance);
}
bool guard_runtime_set_profile_pair_calibrations_mask(uint16_t update_mask,
 const uint32_t means[9],const uint32_t mean_tolerances[9],
 const int32_t differences[9],const uint32_t difference_tolerances[9]){
 if(!dual_sensor_enabled||!update_mask||(update_mask&~0x1ffu)||!means||
    !mean_tolerances||!differences||!difference_tolerances)
  return false;
 uint32_t merged_means[9],merged_mean_tolerances[9];
 int32_t merged_differences[9];uint32_t merged_difference_tolerances[9];
 memcpy(merged_means,pair_mean,sizeof(merged_means));
 memcpy(merged_mean_tolerances,pair_mean_tolerance,sizeof(merged_mean_tolerances));
 memcpy(merged_differences,pair_difference,sizeof(merged_differences));
 memcpy(merged_difference_tolerances,pair_difference_tolerance,sizeof(merged_difference_tolerances));
 for(int i=0;i<9;i++)if(update_mask&(uint16_t)(1u<<i)){
  merged_means[i]=means[i];merged_mean_tolerances[i]=mean_tolerances[i];
  merged_differences[i]=differences[i];
  merged_difference_tolerances[i]=difference_tolerances[i];
 }
 uint16_t mask=(uint16_t)(pair_calibrated_mask|update_mask);
 if(!guard_runtime_validate_profile_pair_calibration_values_mask(mask,merged_means,
   merged_mean_tolerances,merged_differences,merged_difference_tolerances))return false;
 memcpy(pair_mean,merged_means,sizeof(pair_mean));
 memcpy(pair_mean_tolerance,merged_mean_tolerances,sizeof(pair_mean_tolerance));
 memcpy(pair_difference,merged_differences,sizeof(pair_difference));
 memcpy(pair_difference_tolerance,merged_difference_tolerances,
        sizeof(pair_difference_tolerance));
 pair_calibrated_mask=mask;
 return true;
}
bool guard_runtime_set_profile_pair_centers_batch(const uint32_t means[9],
                                                   const int32_t differences[9]){
 return guard_runtime_set_profile_pair_centers_mask(0x1ffu,means,differences);
}
bool guard_runtime_validate_profile_pair_center(uint8_t id,uint32_t mean,
                                                 int32_t difference){
 if(!dual_sensor_enabled||id<1u||id>9u)return false;
 uint32_t means[9];int32_t differences[9];
 memcpy(means,pair_mean,sizeof(means));
 memcpy(differences,pair_difference,sizeof(differences));
 means[id-1u]=mean;differences[id-1u]=difference;
 return guard_runtime_validate_profile_pair_centers_mask(
  (uint16_t)(pair_calibrated_mask|(uint16_t)(1u<<(id-1u))),means,differences);
}
bool guard_runtime_profile_matches_pair(uint8_t id,uint32_t lux1,uint32_t lux2){
 if(!guard_runtime_profile_pair_calibrated(id))return false;
 int64_t mean_delta=(int64_t)lux1+(int64_t)lux2-pair_mean[id-1u];
 int64_t difference_delta=(int64_t)lux2-(int64_t)lux1-pair_difference[id-1u];
 double mean_ratio=(double)mean_delta/(double)pair_mean_tolerance[id-1u];
 double difference_ratio=(double)difference_delta/
                         (double)pair_difference_tolerance[id-1u];
 return mean_ratio*mean_ratio+difference_ratio*difference_ratio<=1.0;
}
bool guard_runtime_set_profile_pair_centers(uint8_t id,uint32_t mean,
                                             int32_t difference){
 if(!guard_runtime_validate_profile_pair_center(id,mean,difference))return false;
 uint32_t means[9];int32_t differences[9];
 memcpy(means,pair_mean,sizeof(means));
 memcpy(differences,pair_difference,sizeof(differences));
 means[id-1u]=mean;differences[id-1u]=difference;
 return guard_runtime_set_profile_pair_centers_mask(
  (uint16_t)(1u<<(id-1u)),means,differences);
}
const char *guard_runtime_profile_name(uint8_t id){(void)id;return "test";}
bool light_sensor_latest_pair(LightSensorSnapshot *snapshot,uint32_t now){
 (void)now;
 if(!snapshot||!live_pair_available)return false;
 *snapshot=live_pair;return true;
}
bool light_sensor_calibration_active(void){return false;}
bool photocell_sensor_latest(uint16_t *adc,uint32_t *mv,uint32_t *age,
 uint32_t now){
 (void)now;
 if(!photocell_live_available||!adc||!mv||!age)return false;
 *adc=photocell_live1;*mv=0u;*age=photocell_live_age1;return true;
}
bool photocell_sensor_latest_second(uint16_t *adc,uint32_t *mv,uint32_t *age,
 uint32_t now){
 (void)now;
 if(!photocell_live_available||!adc||!mv||!age)return false;
 *adc=photocell_live2;*mv=0u;*age=photocell_live_age2;return true;
}
bool photocell_sensor_latest_third(uint16_t *adc,uint32_t *mv,uint32_t *age,
 uint32_t now){
 (void)now;
 if(!photocell_live_available||!adc||!mv||!age)return false;
 *adc=photocell_live3;*mv=0u;*age=photocell_live_age3;return true;
}
uint32_t calibration_store_revision(void){return 42;}
bool light_sensor_calibration_start(uint32_t duration,uint32_t now){(void)duration;(void)now;ready=true;return true;}
bool light_sensor_pair_calibration_start(uint32_t duration,uint32_t now){(void)duration;(void)now;ready=true;pair_result=true;return true;}
bool light_sensor_calibration_take(LightCalibrationResult *r){if(!ready)return false;ready=false;memset(r,0,sizeof(*r));r->valid=true;r->samples=5;r->average_tenths=sample_center;r->dual_sensor=pair_result;if(pair_result){r->mean_center_half_tenths=pair_sample_mean;r->difference_center_tenths=pair_sample_difference;r->average_primary_tenths=1200u;r->average_secondary_tenths=1300u;}pair_result=false;return true;}
void photocell_sensor_capture_start(void){photocell_capture_active=true;}
void photocell_sensor_capture_cancel(void){photocell_capture_active=false;}
void light_sensor_calibration_cancel(void){ready=false;}
bool photocell_sensor_capture_finish_triple(uint16_t *c1,uint16_t *c2,
 uint16_t *c3){
 if(!photocell_capture_active||!c1||!c2||!c3)return false;
 photocell_capture_active=false;
 if(fail_photo_capture)return false;
 *c1=photocell_capture_center;*c2=photocell2_capture_center;
 *c3=photocell3_capture_center;return true;
}
bool photocell_sensor_capture_finish(uint16_t *center){
 if(!photocell_capture_active||!center)return false;
 photocell_capture_active=false;*center=photocell_capture_center;return true;
}
bool photocell_sensor_capture_finish_pair(uint16_t *center,uint16_t *center2){
 if(!photocell_capture_active||!center||!center2)return false;
 photocell_capture_active=false;*center=photocell_capture_center;
 *center2=photocell2_capture_center;return true;
}
bool arm_uart_sound_calibration_start(uint32_t n,uint16_t d){(void)n;(void)d;return false;}
bool arm_uart_sound_calibration_take(uint16_t *a,uint16_t *p){(void)a;(void)p;return false;}
bool calibration_store_sound_set(uint16_t a,uint16_t b,uint16_t c,uint16_t d,uint16_t e){(void)a;(void)b;(void)c;(void)d;(void)e;return false;}
static void assert_shared_fit(void){
 assert(lo[0]==70&&hi[0]==125);
 assert(lo[1]==126&&hi[1]==175);
 assert(lo[2]==176&&hi[2]==230);
}
int main(void){
 dual_sensor_enabled=true;
 calibration_runtime_init(NULL);
 assert(calibration_runtime_blue_long(0));
 char event[512];uint16_t restored_photo_center,restored_photo_center2;
 assert(calibration_runtime_take_event(event,sizeof(event)));
 assert(strstr(event,"EVT|CAL|mode=ready|kind=light|dual=1")!=NULL);
 dual_sensor_enabled=false;
 calibration_runtime_init(NULL);assert(calibration_runtime_blue_long(0));
 assert(calibration_runtime_yellow_short(1));calibration_runtime_service(5001);
 assert_shared_fit();assert((saved_mask&0x1ffu)==0x1ffu&&margin==30);
 /* Persistent inputs stay untrimmed; the runtime holds the fitted intervals. */
 assert(base_lo[0]==70&&base_hi[0]==130);
 assert(base_lo[1]==120&&base_hi[1]==180);
 assert(calibration_runtime_take_event(event,sizeof(event)));
 assert(strstr(event,"changed=1,2,3")!=NULL);

 /* A failed flash write must not alter the active fitted ranges. */
 fail_save=true;uint32_t before=hi[0];
 assert(calibration_runtime_yellow_short(6000));calibration_runtime_service(11000);
 assert(hi[0]==before);fail_save=false;

 /* Recalibrating B and C in turn gives the same balanced fit, not cumulative trimming. */
 assert(calibration_runtime_blue_short(12000));sample_center=150;
 assert(calibration_runtime_yellow_short(12001));calibration_runtime_service(17001);
 assert_shared_fit();
 assert(calibration_runtime_blue_short(18000));sample_center=200;
 assert(calibration_runtime_yellow_short(18001));calibration_runtime_service(23001);
 assert_shared_fit();
 /* Non-overlapping profiles retain the configured full +/-2.0-lux range. */
 assert(calibration_runtime_blue_short(24000));margin=20;sample_center=400;
 assert(calibration_runtime_yellow_short(24001));calibration_runtime_service(29001);
 assert(lo[3]==380&&hi[3]==420&&base_lo[3]==380&&base_hi[3]==420&&margin==20);

 /* A reboot reconstructs the same fit from the saved nominal ranges. */
 calibration_runtime_init(NULL);assert_shared_fit();
 /* Importing the fitted board ranges and sending them back must preserve the
  * original nominal ranges instead of cementing the trimmed values. */
 uint32_t sync_low[9],sync_high[9],sync_center[9];
 assert(calibration_runtime_light_snapshot(sync_low,sync_high,sync_center));
 assert(calibration_runtime_light_sync(sync_low,sync_high,sync_center,margin));
 assert_shared_fit();assert(base_lo[0]==70&&base_hi[0]==130);

 /* Paired physical calibration stores both feature centers for one profile
  * while preserving the descriptor's two-axis tolerance ellipse. */
 dual_sensor_enabled=true;photocell_enabled=true;
 pair_mean[0]=2000u;pair_difference[0]=100;
 pair_calibrated_mask=1u;
 calibration_runtime_init(NULL);assert(calibration_runtime_blue_long(30000u));
 assert(calibration_runtime_take_event(event,sizeof(event))&&strstr(event,"dual=1"));
 assert(calibration_runtime_yellow_short(30001u));
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"mode=started|kind=light|dual=1"));
 calibration_runtime_service(35001u);
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"mode=saved|kind=light|dual=1"));
 assert(strstr(event,"lux1=120.0|lux2=130.0")&&
        strstr(event,"contrast-tenths=110"));
 assert(strstr(event,"photocell-calibrated=1|photocell-adc=187")&&
        strstr(event,"photocell2-calibrated=1|photocell2-adc=287"));
 assert(photocell_centers[0]==187u&&photocell_tolerances[0]==150u&&
        (photocell_saved_center_mask&1u)&&(photocell_runtime_mask&1u));
 assert(photocell2_centers[0]==287u&&photocell2_tolerances[0]==150u&&
        (photocell2_saved_center_mask&1u)&&(photocell2_runtime_mask&1u));
 assert(pair_mean[0]==pair_sample_mean&&
        pair_difference[0]==pair_sample_difference);
 uint32_t restored_mean;int32_t restored_difference;
 assert(calibration_store_dual_light_get(1,&restored_mean,&restored_difference));
 assert(restored_mean==pair_sample_mean&&
        restored_difference==pair_sample_difference);
 uint32_t restored_mean_tolerance,restored_difference_tolerance;
 assert(calibration_store_dual_light_tolerance_get(
        1,&restored_mean_tolerance,&restored_difference_tolerance));
 assert(restored_mean_tolerance==pair_mean_tolerance[0]&&
        restored_difference_tolerance==pair_difference_tolerance[0]);

 /* Manual triple capture stores all channels, preserves independent tolerance,
  * and restores channel three after reinitialization. */
 triple_photocell_enabled=true;
 stored_photocell2_tolerances[0]=173u;
 photocell3_tolerances[0]=211u;
 assert(calibration_runtime_yellow_short(35002u));
 calibration_runtime_service(40002u);
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"photocell3-calibrated=1|photocell3-adc=387|photocell3-tolerance=211"));
 assert(photocell3_centers[0]==387u&&photocell3_tolerances[0]==211u&&
        (photocell3_saved_center_mask&1u)&&(photocell3_runtime_mask&1u));
 assert(photocell2_tolerances[0]==173u);
 photocell3_centers[0]=0u;photocell3_runtime_mask=0u;
 calibration_runtime_init(NULL);
 assert(photocell3_centers[0]==387u&&photocell3_tolerances[0]==211u&&
        (photocell3_runtime_mask&1u));
 /* Incomplete capture must not invent or overwrite any LDR center. */
 assert(calibration_runtime_blue_long(40003u));
 fail_photo_capture=true;photocell3_capture_center=999u;
 assert(calibration_runtime_yellow_short(40004u));
 calibration_runtime_service(45004u);
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"photocell3-calibrated=0"));
 assert(photocell3_centers[0]==387u&&stored_photocell3_centers[0]==387u);
 fail_photo_capture=false;
 /* A failed LDR flash transaction must not mutate live LDR centers. */
 fail_photo_save=true;
 assert(calibration_runtime_yellow_short(45005u));
 calibration_runtime_service(50005u);
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"ERR|CAL|PHOTO-SAVE"));
 assert(photocell3_centers[0]==387u&&stored_photocell3_centers[0]==387u);
 fail_photo_save=false;photocell3_capture_center=387u;
 triple_photocell_enabled=false;
 assert(calibration_runtime_blue_long(45005u));
 assert(calibration_runtime_blue_long(45006u));
 photocell_enabled=false;
 /* A measured BH1750 overlap is saved; runtime can defer that pair to LDRs. */
 assert(calibration_runtime_blue_short(36000u)); /* profile 2 */
 pair_sample_mean=pair_mean[0];pair_sample_difference=pair_difference[0];
 assert(calibration_runtime_yellow_short(36001u));
 calibration_runtime_service(41001u);
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"mode=saved|kind=light|dual=1"));
 assert((pair_saved_mask&(1u<<1))&&pair_mean[1]==pair_mean[0]&&
        pair_difference[1]==pair_difference[0]);
 uint32_t overlap_saved_mean=pair_mean[1];
 int32_t overlap_saved_difference=pair_difference[1];

 /* A failed flash transaction restores the in-memory center. */
 pair_sample_mean=4100u;pair_sample_difference=210;fail_save=true;
 assert(calibration_runtime_yellow_short(42000u));
 calibration_runtime_service(47000u);
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"ERR|CAL|SAVE"));
 assert(pair_mean[1]==overlap_saved_mean&&
        pair_difference[1]==overlap_saved_difference);
 fail_save=false;
 /* A freshly exported partial descriptor can start with no calibrated rows;
  * one physical button sample must be enough to activate its first profile. */
 pair_calibrated_mask=0u;pair_saved_mask=0u;pair_tolerance_saved_mask=0u;
 pair_sample_mean=2050u;pair_sample_difference=110;
 calibration_runtime_init(NULL);
 assert(guard_runtime_dual_calibration_mask()==0u);
 assert(calibration_runtime_blue_long(48000u));
 assert(calibration_runtime_yellow_short(48001u));
 calibration_runtime_service(53001u);
 assert(calibration_runtime_take_event(event,sizeof(event))&&
        strstr(event,"mode=saved|kind=light|dual=1"));
 assert(pair_calibrated_mask==1u&&pair_saved_mask==1u);
 /* Studio's per-profile sync persists tolerance overrides alongside centers;
  * a reboot restores both values into the active classifier. */
 pair_saved_mean_tolerance[0]=80u;
 pair_saved_difference_tolerance[0]=40u;
 pair_tolerance_saved_mask|=1u;
 calibration_runtime_init(NULL);
 assert(pair_mean_tolerance[0]==80u&&pair_difference_tolerance[0]==40u);

 /* A stable recognized profile adapts only after a two-second robust window.
  * The center step is bounded, tolerances stay fixed, and flash is written
  * once only after Guard stops. */
 dual_sensor_enabled=true;pair_saved_mask=0u;pair_tolerance_saved_mask=0u;
 pair_calibrated_mask=1u;pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean_tolerance[0]=100u;pair_difference_tolerance[0]=50u;
 guard_running=true;guard_paused_state=false;active_profile=1u;
 live_pair_available=true;memset(&live_pair,0,sizeof(live_pair));
 live_pair.primary_valid=true;live_pair.secondary_present=true;
 live_pair.secondary_valid=true;live_pair.primary_lux_tenths=960u;
 live_pair.secondary_lux_tenths=1080u;
 calibration_runtime_init(NULL);
 calibration_runtime_service(0u);
 for(uint32_t now=130u;now<2000u;now+=130u)
  calibration_runtime_service(now);
 calibration_runtime_service(2000u);
 assert(pair_mean[0]==2010u&&pair_difference[0]==105);
 assert(pair_mean_tolerance[0]==100u&&pair_difference_tolerance[0]==50u);
 assert(pair_saved_mask==0u);
 guard_running=false;calibration_runtime_service(2010u);
 assert(calibration_store_dual_light_get(1,&restored_mean,&restored_difference));
 assert(restored_mean==2010u&&restored_difference==105);
 assert(pair_saved_mean_tolerance[0]==100u&&
        pair_saved_difference_tolerance[0]==50u);

 /* A noisy window is ignored, even if its median is displaced. */
 pair_saved_mask=0u;pair_tolerance_saved_mask=0u;
 pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean_tolerance[0]=300u;pair_difference_tolerance[0]=100u;
 guard_running=true;active_profile=1u;calibration_runtime_init(NULL);
 calibration_runtime_service(3000u);
 for(uint32_t now=3130u;now<5000u;now+=130u){
  live_pair.primary_lux_tenths=(now/130u)%2u?1015u:915u;
  live_pair.secondary_lux_tenths=live_pair.primary_lux_tenths+120u;
  calibration_runtime_service(now);
 }
 calibration_runtime_service(5000u);
 assert(pair_mean[0]==2000u&&pair_difference[0]==100);

 /* Center motion that would reduce separation from another calibrated profile
  * is rejected without changing either center. */
 pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean[1]=2101u;pair_difference[1]=105;
 pair_mean_tolerance[0]=pair_mean_tolerance[1]=40u;
 pair_difference_tolerance[0]=pair_difference_tolerance[1]=20u;
 pair_calibrated_mask=3u;
 live_pair.primary_lux_tenths=953u;live_pair.secondary_lux_tenths=1058u;
 guard_running=true;active_profile=1u;calibration_runtime_init(NULL);
 calibration_runtime_service(6000u);
 for(uint32_t now=6130u;now<8000u;now+=130u)
  calibration_runtime_service(now);
 calibration_runtime_service(8000u);
 assert(pair_mean[0]==2000u&&pair_difference[0]==100);
 guard_running=false;calibration_runtime_service(8010u);

 /* A uniquely recognized BH1750 pair can seed both photocells automatically.
  * The LDRs are learned from a fresh stable two-second window and saved only
  * after Guard stops. */
 dual_sensor_enabled=true;photocell_enabled=true;guard_running=true;
 guard_paused_state=false;active_profile=1u;unique_primary_result=1u;
 unique_secondary_result=1u;photocell_pair_unique=false;
 pair_calibrated_mask=1u;pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean_tolerance[0]=100u;pair_difference_tolerance[0]=50u;
 pair_saved_mask=pair_tolerance_saved_mask=0u;
 photocell_saved_center_mask=photocell_saved_tolerance_mask=0u;
 photocell2_saved_center_mask=photocell2_saved_tolerance_mask=0u;
 photocell_runtime_mask=photocell2_runtime_mask=0u;
 memset(photocell_centers,0,sizeof(photocell_centers));
 memset(photocell2_centers,0,sizeof(photocell2_centers));
 for(int i=0;i<9;i++)photocell_tolerances[i]=photocell2_tolerances[i]=150u;
 live_pair_available=true;memset(&live_pair,0,sizeof(live_pair));
 live_pair.primary_valid=live_pair.secondary_present=live_pair.secondary_valid=true;
 live_pair.primary_lux_tenths=953u;live_pair.secondary_lux_tenths=1058u;
 photocell_live_available=true;photocell_live1=267u;photocell_live2=367u;
 photocell_live_age1=photocell_live_age2=0u;
 calibration_runtime_init(NULL);
 calibration_runtime_service(0u);
 for(uint32_t now=130u;now<2000u;now+=130u)
  calibration_runtime_service(now);
 calibration_runtime_service(2000u);
 assert(photocell_centers[0]==267u&&photocell2_centers[0]==367u);
 assert(photocell_tolerances[0]==150u&&photocell2_tolerances[0]==150u);
 assert((photocell_runtime_mask&1u)&&(photocell2_runtime_mask&1u));
 assert(photocell_saved_center_mask==0u&&photocell2_saved_center_mask==0u);
 guard_running=false;calibration_runtime_service(2010u);
 assert(calibration_store_photocell_center_get(1,&restored_photo_center));
 assert(calibration_store_photocell2_center_get(1,&restored_photo_center2));
 assert(restored_photo_center==267u&&restored_photo_center2==367u);

 /* Subsequent self-calibration moves each center by at most eight ADC counts
  * per window and leaves both tolerances unchanged. */
 guard_running=true;photocell_live1=400u;photocell_live2=500u;
 calibration_runtime_init(NULL);calibration_runtime_service(3000u);
 for(uint32_t now=3130u;now<5000u;now+=130u)
  calibration_runtime_service(now);
 calibration_runtime_service(5000u);
 assert(photocell_centers[0]==275u&&photocell2_centers[0]==375u);
 assert(photocell_tolerances[0]==150u&&photocell2_tolerances[0]==150u);
 assert(calibration_store_photocell_center_get(1,&restored_photo_center));
 assert(restored_photo_center==267u); /* deferred while Guard is running */
 guard_running=false;calibration_runtime_service(5010u);
 assert(calibration_store_photocell_center_get(1,&restored_photo_center));
 assert(restored_photo_center==275u);
 assert(calibration_store_photocell2_center_get(1,&restored_photo_center2));
 assert(restored_photo_center2==375u);

 /* When only the secondary axis is unique, the primary is ambiguous, and
  * both photocells uniquely confirm the active location, adjust L1 alone. */
 pair_saved_mask=pair_tolerance_saved_mask=0u;
 pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean_tolerance[0]=100u;pair_difference_tolerance[0]=50u;
 photocell_pair_unique=true;unique_primary_result=0u;
 unique_secondary_result=1u;live_pair.primary_lux_tenths=1100u;
 live_pair.secondary_lux_tenths=1050u;
 guard_running=true;active_profile=1u;calibration_runtime_init(NULL);
 calibration_runtime_service(6000u);
 for(uint32_t now=6130u;now<8000u;now+=130u)
  calibration_runtime_service(now);
 calibration_runtime_service(8000u);
 assert(pair_mean[0]==2010u&&pair_difference[0]==90);
 assert((pair_mean[0]+pair_difference[0]+1u)/2u==1050u);
 assert(pair_mean_tolerance[0]==100u&&pair_difference_tolerance[0]==50u);
 assert(pair_saved_mask==0u);
 guard_running=false;calibration_runtime_service(8010u);
 assert(calibration_store_dual_light_get(1,&restored_mean,&restored_difference));
 assert(restored_mean==2010u&&restored_difference==90);

 /* Recovery is symmetric: with L2 ambiguous, unique L1 plus the same
  * photocell pair moves only L2 and preserves the primary center. */
 pair_saved_mask=pair_tolerance_saved_mask=0u;
 pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean_tolerance[0]=100u;pair_difference_tolerance[0]=50u;
 photocell_pair_unique=true;unique_primary_result=1u;
 unique_secondary_result=0u;live_pair.primary_lux_tenths=950u;
 live_pair.secondary_lux_tenths=1200u;
 guard_running=true;active_profile=1u;calibration_runtime_init(NULL);
 calibration_runtime_service(9000u);
 for(uint32_t now=9130u;now<11000u;now+=130u)
  calibration_runtime_service(now);
 calibration_runtime_service(11000u);
 assert(pair_mean[0]==2010u&&pair_difference[0]==110);
 assert((pair_mean[0]-pair_difference[0]+1u)/2u==950u);
 assert(pair_mean_tolerance[0]==100u&&pair_difference_tolerance[0]==50u);
 guard_running=false;calibration_runtime_service(11010u);
 assert(calibration_store_dual_light_get(1,&restored_mean,&restored_difference));
 assert(restored_mean==2010u&&restored_difference==110);

 /* A stale/misaligned photocell pair cannot seed or move either center. */
 pair_saved_mask=pair_tolerance_saved_mask=0u;
 unique_primary_result=unique_secondary_result=1u;
 photocell_pair_unique=false;live_pair.primary_lux_tenths=953u;
 live_pair.secondary_lux_tenths=1058u;
 photocell_live1=400u;photocell_live2=500u;
 photocell_live_age1=0u;photocell_live_age2=300u;
 guard_running=true;calibration_runtime_init(NULL);
 calibration_runtime_service(9000u);
 for(uint32_t now=9130u;now<11000u;now+=130u)
  calibration_runtime_service(now);
 calibration_runtime_service(11000u);
 assert(photocell_centers[0]==275u&&photocell2_centers[0]==375u);
 guard_running=false;

 /* The legacy triple learner must not change RAM or queue a Flash write,
  * even for stable inputs that formerly passed its five-second criteria. */
 dual_sensor_enabled=true;photocell_enabled=true;
 triple_photocell_enabled=true;guard_running=true;guard_paused_state=false;
 active_profile=1u;pair_calibrated_mask=1u;
 pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean_tolerance[0]=100u;pair_difference_tolerance[0]=50u;
 pair_mean[1]=4000u;pair_difference[1]=200;
 pair_saved_mask=pair_tolerance_saved_mask=0u;
 unique_primary_result=0u;unique_secondary_result=1u;
 photocell_runtime_mask=photocell2_runtime_mask=photocell3_runtime_mask=1u;
 photocell_centers[0]=100u;photocell2_centers[0]=200u;
 photocell3_centers[0]=300u;
 photocell_tolerances[0]=photocell2_tolerances[0]=
  photocell3_tolerances[0]=150u;
 photocell_saved_center_mask=photocell_saved_tolerance_mask=0u;
 photocell2_saved_center_mask=photocell2_saved_tolerance_mask=0u;
 photocell3_saved_center_mask=photocell3_saved_tolerance_mask=0u;
 live_pair_available=true;memset(&live_pair,0,sizeof(live_pair));
 live_pair.primary_valid=live_pair.secondary_present=live_pair.secondary_valid=true;
 live_pair.primary_lux_tenths=1100u;live_pair.secondary_lux_tenths=1050u;
 photocell_live_available=true;photocell_live1=100u;
 photocell_live2=200u;photocell_live3=700u;
 photocell_live_age1=photocell_live_age2=photocell_live_age3=0u;
 calibration_runtime_init(NULL);
 calibration_runtime_service(0u);
 for(uint32_t now=150u;now<=5100u;now+=150u)
  calibration_runtime_service(now);
 assert(pair_mean[0]==2000u&&pair_difference[0]==100);
 assert(pair_mean_tolerance[0]==100u&&pair_difference_tolerance[0]==50u);
 assert(photocell_centers[0]==100u&&photocell2_centers[0]==200u);
 assert(photocell3_centers[0]==300u);
 assert(pair_mean[1]==4000u&&pair_difference[1]==200);
 assert(photocell3_centers[1]==0u);
 assert(pair_saved_mask==0u&&photocell3_saved_center_mask==0u);
 guard_running=false;calibration_runtime_service(5200u);
 uint16_t restored_photo3;
 assert(!calibration_store_dual_light_get(1,&restored_mean,
                                          &restored_difference));
 assert(!calibration_store_photocell3_center_get(1,&restored_photo3));
 assert(!calibration_store_photocell_center_get(1,&restored_photo_center));
 assert(!calibration_store_photocell2_center_get(1,&restored_photo_center2));

 /* Exercise every single dissenting input; repeated service calls and
  * subsequent Guard stop cannot enqueue a deferred automatic transaction. */
 for(uint8_t target=0u;target<5u;++target) {
  pair_saved_mask=pair_tolerance_saved_mask=0u;
  photocell_saved_center_mask=photocell_saved_tolerance_mask=0u;
  photocell2_saved_center_mask=photocell2_saved_tolerance_mask=0u;
  photocell3_saved_center_mask=photocell3_saved_tolerance_mask=0u;
  pair_mean[0]=2000u;pair_difference[0]=100;
  pair_mean_tolerance[0]=100u;pair_difference_tolerance[0]=50u;
  photocell_centers[0]=100u;photocell2_centers[0]=200u;
  photocell3_centers[0]=300u;
  photocell_tolerances[0]=photocell2_tolerances[0]=
   photocell3_tolerances[0]=150u;
  photocell_runtime_mask=photocell2_runtime_mask=photocell3_runtime_mask=1u;
  unique_primary_result=target==0u?0u:1u;
  unique_secondary_result=target==1u?0u:1u;
  live_pair.primary_lux_tenths=target==0u?1100u:950u;
  live_pair.secondary_lux_tenths=target==1u?1200u:1050u;
  photocell_live1=target==2u?700u:100u;
  photocell_live2=target==3u?700u:200u;
  photocell_live3=target==4u?700u:300u;
  guard_running=true;calibration_runtime_init(NULL);
  for(uint32_t now=12000u;now<=22500u;now+=150u)
   calibration_runtime_service(now);
  assert(pair_mean[0]==2000u&&pair_difference[0]==100);
  assert(photocell_centers[0]==100u&&photocell2_centers[0]==200u&&
         photocell3_centers[0]==300u);
  guard_running=false;calibration_runtime_service(22600u);
  assert(pair_saved_mask==0u&&pair_tolerance_saved_mask==0u&&
         photocell_saved_center_mask==0u&&photocell2_saved_center_mask==0u&&
         photocell3_saved_center_mask==0u);
 }

 /* No automatic mutation for unstable input either. */
 pair_mean[0]=2000u;pair_difference[0]=100;
 pair_mean_tolerance[0]=100u;pair_difference_tolerance[0]=50u;
 pair_mean[1]=4000u;pair_difference[1]=200;
 pair_saved_mask=pair_tolerance_saved_mask=0u;
 unique_primary_result=0u;unique_secondary_result=1u;
 photocell_runtime_mask=photocell2_runtime_mask=photocell3_runtime_mask=1u;
 photocell_centers[0]=100u;photocell2_centers[0]=200u;
 photocell3_centers[0]=300u;
 photocell_tolerances[0]=photocell2_tolerances[0]=
  photocell3_tolerances[0]=150u;
 photocell_saved_center_mask=photocell_saved_tolerance_mask=0u;
 photocell2_saved_center_mask=photocell2_saved_tolerance_mask=0u;
 photocell3_saved_center_mask=photocell3_saved_tolerance_mask=0u;
 live_pair.primary_lux_tenths=1100u;live_pair.secondary_lux_tenths=1050u;
 photocell_live1=100u;photocell_live2=200u;photocell_live3=700u;
 photocell_live_age1=photocell_live_age2=photocell_live_age3=0u;
 guard_running=true;active_profile=1u;
 calibration_runtime_init(NULL);
 calibration_runtime_service(6000u);
 for(uint32_t now=6150u;now<=11100u;now+=150u) {
  photocell_live3=(now/150u)%2u?700u:1200u;
  calibration_runtime_service(now);
 }
 assert(pair_mean[0]==2000u&&pair_difference[0]==100);
 assert(photocell3_centers[0]==300u);
 assert(pair_saved_mask==0u&&photocell3_saved_center_mask==0u);
 guard_running=false;calibration_runtime_service(11110u);
 assert(!calibration_store_dual_light_get(1,&restored_mean,
                                          &restored_difference));
 assert(!calibration_store_photocell3_center_get(1,&restored_photo3));

 puts("physical calibration: bounded supervised photocell and dual-axis recovery passed");
 return 0;
}
