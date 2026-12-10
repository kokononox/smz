#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LightSensorSnapshot pair_snapshot = {
    .primary_valid = true, .secondary_present = true, .secondary_valid = true,
    .primary_lux_tenths = 950u, .primary_age_ms = 0u,
    .secondary_lux_tenths = 1050u, .secondary_age_ms = 0u
};
static bool photocell_sample_valid[3];
static uint16_t photocell_sample[3];
static uint32_t photocell_age[3];

bool light_sensor_latest(uint32_t *lux_tenths,uint32_t *age_ms,uint32_t now) {
    (void)lux_tenths;(void)age_ms;(void)now;return false;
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
    if(!photocell_sample_valid[0]||!adc_raw||!millivolts||!age_ms)
        return false;
    *adc_raw=photocell_sample[0];*millivolts=0u;*age_ms=photocell_age[0];
    return true;
}
bool photocell_sensor_latest_second(uint16_t *adc_raw,uint32_t *millivolts,
                                    uint32_t *age_ms,uint32_t now) {
    (void)now;
    if(!photocell_sample_valid[1]||!adc_raw||!millivolts||!age_ms)
        return false;
    *adc_raw=photocell_sample[1];*millivolts=0u;*age_ms=photocell_age[1];
    return true;
}
bool photocell_sensor_latest_third(uint16_t *adc_raw,uint32_t *millivolts,
                                   uint32_t *age_ms,uint32_t now) {
    (void)now;
    if(!photocell_sample_valid[2]||!adc_raw||!millivolts||!age_ms)
        return false;
    *adc_raw=photocell_sample[2];*millivolts=0u;*age_ms=photocell_age[2];
    return true;
}

static int require(bool condition,const char *message) {
    if(!condition)fprintf(stderr,"ABVM v9 Guard failure: %s\n",message);
    return condition;
}


int main(int argc,char **argv) {
    if(argc!=2)return 2;
    FILE *f=fopen(argv[1],"rb"); if(!f)return 2;
    fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);
    uint8_t *data=malloc((size_t)n);
    if(!data||fread(data,1,(size_t)n,f)!=(size_t)n)return 2;
    fclose(f);
    AbvmVm vm; GuardRuntimeEvent ev;
    if(!require(abvm_init(&vm,data,(size_t)n),"init vm")||
       !require(guard_runtime_init(&vm),"init guard")||
       !require(!guard_runtime_profile_pair_calibrated(2u),"fixture missing Login")||
       !require(guard_runtime_start(0u),"start"))return 1;
    /* Unknown starting scene must not be labelled Login. */
    vm.status=ABVM_STATUS_COMPLETE; vm.route_id=1u;
    guard_runtime_service(&vm,1u);
    if(!require(!guard_runtime_paused()&&!guard_runtime_missing_calibration_profile(),"unknown startup no guessed profile"))return 1;
    guard_runtime_observe_pair_with_triple_photocells(&vm,950u,1050u,
        true,1000u,true,900u,true,800u,10u);
    guard_runtime_observe_pair_with_triple_photocells(&vm,950u,1050u,
        true,1000u,true,900u,true,800u,110u);
    if(!require(guard_runtime_take_event(&ev)&&ev.type==GUARD_EVENT_ROUTE&&
        guard_runtime_stage()==1u&&vm.status==ABVM_STATUS_RUNNING,"Desktop running"))return 1;
    guard_runtime_service(&vm,120u);
    if(!require(!guard_runtime_paused(),"running Desktop must not be cut short"))return 1;
    vm.status=ABVM_STATUS_COMPLETE; vm.route_id=12u;
    guard_runtime_service(&vm,130u);
    if(!require(!guard_runtime_paused(),"unrelated completion must not trip"))return 1;
    vm.route_id=1u;
    guard_runtime_service(&vm,140u);
    if(!require(guard_runtime_take_event(&ev)&&ev.type==GUARD_EVENT_REQUIRED_CALIBRATION_MISSING&&
        ev.profile_id==2u&&guard_runtime_paused()&&guard_runtime_missing_calibration_profile()==2u,
        "ordered requirement reports missing Login")||
       !require(!guard_runtime_resume(),"resume blocked while missing"))return 1;
    uint32_t means[9],mt[9],dt[9]; int32_t diffs[9];
    for(uint8_t i=0;i<9u;i++)if(!guard_runtime_get_profile_pair_calibration(i+1u,&means[i],&mt[i],&diffs[i],&dt[i]))return 1;
    if(!require(guard_runtime_set_profile_pair_calibrations_mask(2u,means,mt,diffs,dt),"set pair")||
       !require(guard_runtime_resume()&&!guard_runtime_missing_calibration_profile(),"resume after calibration"))return 1;
    guard_runtime_service(&vm,150u);
    if(!require(!guard_runtime_paused(),"no retrip after calibration"))return 1;
    guard_runtime_stop();
    if(!require(guard_runtime_init(&vm)&&guard_runtime_start_after_restart(200u),"post restart"))return 1;
    vm.status=ABVM_STATUS_COMPLETE;vm.route_id=3u;
    guard_runtime_service(&vm,210u);
    if(!require(guard_runtime_take_event(&ev)&&ev.type==GUARD_EVENT_REQUIRED_CALIBRATION_MISSING&&ev.profile_id==2u,
        "post-startup checks expected Login"))return 1;
    guard_runtime_stop(); free(data);puts("required calibration alarm smoke passed");return 0;
}
