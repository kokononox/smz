#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"

#include <stdio.h>
#include <stdlib.h>

bool light_sensor_latest(uint32_t *lux_tenths,uint32_t *age_ms,uint32_t now) {
    (void)lux_tenths;(void)age_ms;(void)now;return false;
}
bool light_sensor_latest_pair(LightSensorSnapshot *snapshot,uint32_t now) {
    (void)snapshot;(void)now;return false;
}
bool photocell_sensor_latest(uint16_t *adc_raw,uint32_t *millivolts,
                             uint32_t *age_ms,uint32_t now) {
    (void)adc_raw;(void)millivolts;(void)age_ms;(void)now;return false;
}
bool photocell_sensor_latest_second(uint16_t *adc_raw,uint32_t *millivolts,
                                    uint32_t *age_ms,uint32_t now) {
    (void)adc_raw;(void)millivolts;(void)age_ms;(void)now;return false;
}

static int require(bool condition,const char *message) {
    if(!condition)fprintf(stderr,"ABVM v9 Guard failure: %s\n",message);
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

    AbvmVm vm;
    uint16_t center=0u,tolerance=0u;
    bool calibrated=false;
    uint16_t centers1[9]={1111u},tolerances1[9]={101u};
    uint16_t centers2[9]={2222u},tolerances2[9]={102u};
    uint16_t centers3[9]={3333u},tolerances3[9]={103u};
    int ok=require(abvm_init(&vm,image,(size_t)length),"ABP image")&&
        require(guard_runtime_init(&vm),"v9 descriptor")&&
        require(guard_runtime_photocell_enabled(),"photocell mode enabled")&&
        require(guard_runtime_triple_photocell_enabled(),"triple photocell mode enabled")&&
        require(guard_runtime_get_profile_photocell_calibration(
            1u,&center,&tolerance,&calibrated)&&calibrated&&
            center==1000u&&tolerance==150u,"photocell 1 values")&&
        require(guard_runtime_get_profile_photocell2_calibration(
            1u,&center,&tolerance,&calibrated)&&calibrated&&
            center==900u&&tolerance==125u,"photocell 2 values")&&
        require(guard_runtime_get_profile_photocell3_calibration(
            1u,&center,&tolerance,&calibrated)&&calibrated&&
            center==800u&&tolerance==175u,"photocell 3 values")&&
        require(guard_runtime_set_profile_photocell_triple_calibrations_mask(
            1u,centers1,tolerances1,1u,centers2,tolerances2,0u,
            centers3,tolerances3,1u),"atomic triple runtime update")&&
        require(guard_runtime_get_profile_photocell_calibration(
            1u,&center,&tolerance,&calibrated)&&calibrated&&
            center==1111u&&tolerance==101u,"updated photocell 1")&&
        require(guard_runtime_get_profile_photocell2_calibration(
            1u,&center,&tolerance,&calibrated)&&!calibrated&&
            center==2222u&&tolerance==102u,"updated photocell 2 state")&&
        require(guard_runtime_get_profile_photocell3_calibration(
            1u,&center,&tolerance,&calibrated)&&calibrated&&
            center==3333u&&tolerance==103u,"updated photocell 3")&&
        require(!guard_runtime_profile_matches_photocells(1u,1000u,900u),
            "v9 does not fall back to the two-photocell policy");
    if(ok){
        tolerances2[0]=0u;
        ok=require(!guard_runtime_set_profile_photocell_triple_calibrations_mask(
                1u,centers1,tolerances1,1u,centers2,tolerances2,0u,
                centers3,tolerances3,1u),
            "invalid triple update rejected before mutation")&&
            require(guard_runtime_get_profile_photocell_calibration(
                1u,&center,&tolerance,&calibrated)&&calibrated&&
                center==1111u&&tolerance==101u,
                "failed triple update leaves prior channels intact");
    }
    free(image);
    return ok?0:1;
}