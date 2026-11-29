#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"

#include <stdio.h>
#include <stdlib.h>

static LightSensorSnapshot pair_snapshot;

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
    (void)adc_raw;(void)millivolts;(void)age_ms;(void)now;
    return false;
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
       !require(guard_runtime_photocell_enabled(),"photocell experiment enabled")||
       !require(guard_runtime_start(0u),"runtime starts with fresh pair"))
        return 1;

    /* The dual sensors have no match at 125 Lux. Two photocell windows overlap
     * with centers 1000/1200 and tolerance 150; their split is 1100/1101. */
    guard_runtime_observe_pair_with_photocell(&vm,1250u,1250u,true,1100u,10u);
    GuardRuntimeEvent event;
    if(!require(guard_runtime_take_event(&event)&&event.type==GUARD_EVENT_STATE&&
                event.profile_id==1u,"overlap midpoint belongs to the lower ADC center"))
        return 1;

    guard_runtime_observe_pair_with_photocell(&vm,1250u,1250u,true,1101u,20u);
    if(!require(guard_runtime_take_event(&event)&&event.type==GUARD_EVENT_STATE&&
                event.profile_id==2u,"ADC value above midpoint selects adjacent profile"))
        return 1;

    /* A confident dual match must win even when the photocell points elsewhere. */
    guard_runtime_stop();
    pair_snapshot.primary_lux_tenths=1000u;
    pair_snapshot.secondary_lux_tenths=1000u;
    if(!require(guard_runtime_start(30u),"runtime restarts with fresh pair"))
        return 1;
    guard_runtime_observe_pair_with_photocell(&vm,950u,1050u,true,1101u,40u);
    if(!require(guard_runtime_take_event(&event)&&event.type==GUARD_EVENT_STATE&&
                event.profile_id==1u,
                "unique dual-sensor result ignores conflicting photocell"))
        return 1;
    free(image);
    puts("ABVM photocell ambiguity and overlap-split contracts passed");
    return 0;
}