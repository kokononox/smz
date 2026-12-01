#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"

#include <stdio.h>
#include <stdlib.h>

static LightSensorSnapshot pair_snapshot;
static bool photocell1_sample_valid,photocell2_sample_valid;
static uint16_t photocell1_sample,photocell2_sample;
static uint32_t photocell1_age,photocell2_age;

bool light_sensor_latest(uint32_t *lux_tenths,uint32_t *age_ms,uint32_t now) {
    (void)now;
    if(!lux_tenths||!age_ms)return false;
    *lux_tenths=pair_snapshot.primary_lux_tenths;
    *age_ms=pair_snapshot.primary_age_ms;
    return pair_snapshot.primary_valid;
}
bool light_sensor_latest_pair(LightSensorSnapshot *snapshot,uint32_t now) {
    (void)now;
    if(!snapshot)return false;
    *snapshot=pair_snapshot;
    return true;
}
bool photocell_sensor_latest(uint16_t *adc_raw,uint32_t *millivolts,
                             uint32_t *age_ms,uint32_t now) {
    (void)now;
    if(!photocell1_sample_valid||!adc_raw||!millivolts||!age_ms)return false;
    *adc_raw=photocell1_sample;*millivolts=0u;*age_ms=photocell1_age;
    return true;
}
bool photocell_sensor_latest_second(uint16_t *adc_raw,uint32_t *millivolts,
                                    uint32_t *age_ms,uint32_t now) {
    (void)now;
    if(!photocell2_sample_valid||!adc_raw||!millivolts||!age_ms)return false;
    *adc_raw=photocell2_sample;*millivolts=0u;*age_ms=photocell2_age;
    return true;
}

static int require(bool condition,const char *message) {
    if(!condition)fprintf(stderr,"ABVM photocell Guard failure: %s\n",message);
    return condition;
}

int main(int argc,char **argv) {
    if(argc!=2)return 2;
    FILE *file=fopen(argv[1],"rb");
    if(!file)return 2;
    fseek(file,0,SEEK_END);
    long length=ftell(file);
    rewind(file);
    uint8_t *image=malloc((size_t)length);
    if(!image||fread(image,1,(size_t)length,file)!=(size_t)length)return 2;
    fclose(file);

    pair_snapshot=(LightSensorSnapshot){
        .primary_valid=true,.secondary_present=true,.secondary_valid=true,
        .primary_lux_tenths=1000u,.primary_age_ms=0u,
        .secondary_lux_tenths=1000u,.secondary_age_ms=0u
    };
    AbvmVm vm;
    if(!require(abvm_init(&vm,image,(size_t)length),"ABP image")||
       !require(guard_runtime_init(&vm),"v8 descriptor")||
       !require(guard_runtime_photocell_enabled(),"photocell experiment enabled"))
        return 1;
    uint16_t centers2[9]={0},tolerances2[9]={0};
    for(uint8_t i=0u;i<9u;++i) {
        centers2[i]=(uint16_t)(2000u+(uint16_t)i*200u);
        tolerances2[i]=150u;
    }
    if(!require(guard_runtime_set_profile_photocell2_calibrations_mask(
                    0x01ffu,centers2,tolerances2),
                "second-photocell profile calibration"))return 1;
    if(!require(guard_runtime_start(0u),"runtime starts with fresh pair"))
        return 1;
    pair_snapshot.primary_lux_tenths=1250u;
    pair_snapshot.secondary_lux_tenths=1250u;
    photocell1_sample_valid=photocell2_sample_valid=true;
    photocell1_sample=1100u;photocell2_sample=2100u;
    photocell1_age=photocell2_age=0u;

    /* BH1750s have no unique result at 125 Lux. All nine profiles are
     * calibrated independently for both LDRs; adjacent splits are 1100/1101
     * and 2100/2101. Both windows must select the same unique profile. */
    guard_runtime_service(&vm,10u);
    GuardRuntimeEvent event;
    if(!require(guard_runtime_take_event(&event)&&event.type==GUARD_EVENT_STATE&&
                event.profile_id==1u,"both photocells agree on the lower profile"))
        return 1;

    photocell1_sample=1101u;photocell2_sample=2101u;
    guard_runtime_service(&vm,20u);
    if(!require(guard_runtime_take_event(&event)&&event.type==GUARD_EVENT_STATE&&
                event.profile_id==2u,"both photocells agree on the adjacent profile"))
        return 1;

    guard_runtime_stop();
    if(!require(guard_runtime_start(30u),"runtime restarts for stale-pair check"))
        return 1;
    photocell1_sample_valid=photocell2_sample_valid=true;
    photocell1_sample=1100u;photocell2_sample=2100u;
    photocell1_age=0u;photocell2_age=300u;
    guard_runtime_service(&vm,35u);
    if(!require(!guard_runtime_take_event(&event),
                "skewed photocell readings cannot adjudicate"))return 1;

    guard_runtime_stop();
    photocell1_sample_valid=photocell2_sample_valid=false;
    if(!require(guard_runtime_init(&vm),"runtime reinitializes without LDR2 data")||
       !require(guard_runtime_start(30u),"runtime starts before full LDR2 calibration"))
        return 1;
    guard_runtime_observe_pair_with_photocells(
        &vm,1250u,1250u,true,1100u,true,2100u,35u);
    if(!require(!guard_runtime_take_event(&event),
                "partial LDR2 calibration cannot claim a unique profile"))return 1;
    if(!require(guard_runtime_set_profile_photocell2_calibrations_mask(
                    0x01ffu,centers2,tolerances2),
                "restores complete second-photocell calibration"))return 1;
    guard_runtime_stop();
    if(!require(guard_runtime_start(40u),"runtime restarts for disagreement"))
        return 1;
    guard_runtime_observe_pair_with_photocells(
        &vm,1250u,1250u,true,1100u,true,2101u,50u);
    if(!require(!guard_runtime_take_event(&event),
                "disagreeing photocells cannot adjudicate"))return 1;
    guard_runtime_observe_pair_with_photocells(
        &vm,1250u,1250u,true,1100u,false,0u,60u);
    if(!require(!guard_runtime_take_event(&event),
                "one missing photocell cannot adjudicate"))return 1;

    /* A unique BH1750 result still wins even when both photocells indicate P2. */
    guard_runtime_stop();
    pair_snapshot.primary_lux_tenths=1000u;
    pair_snapshot.secondary_lux_tenths=1000u;
    if(!require(guard_runtime_start(70u),"runtime restarts with fresh pair"))
        return 1;
    guard_runtime_observe_pair_with_photocells(
        &vm,950u,1050u,true,1101u,true,2101u,80u);
    if(!require(guard_runtime_take_event(&event)&&event.type==GUARD_EVENT_STATE&&
                event.profile_id==1u,
                "unique dual-sensor result ignores conflicting photocells"))
        return 1;
    free(image);
    puts("ABVM photocell ambiguity and overlap-split contracts passed");
    return 0;
}