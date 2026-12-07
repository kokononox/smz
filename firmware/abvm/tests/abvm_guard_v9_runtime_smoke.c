#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LightSensorSnapshot pair_snapshot = {
    .primary_valid = true, .secondary_present = true, .secondary_valid = true,
    .primary_lux_tenths = 1000u, .primary_age_ms = 0u,
    .secondary_lux_tenths = 1000u, .secondary_age_ms = 0u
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

static bool make_pair_profiles_ambiguous(void) {
    uint32_t means[9],mean_tolerances[9],difference_tolerances[9];
    int32_t differences[9];
    for(uint8_t id=1u;id<=9u;++id)
        if(!guard_runtime_get_profile_pair_calibration(id,&means[id-1u],
                &mean_tolerances[id-1u],&differences[id-1u],
                &difference_tolerances[id-1u]))
            return false;
    means[1]=means[0];
    differences[1]=70;
    return guard_runtime_set_profile_pair_calibrations_mask(
        2u,means,mean_tolerances,differences,difference_tolerances);
}

static bool move_second_profile_away_from_primary_axis(void) {
    uint32_t means[9],mean_tolerances[9],difference_tolerances[9];
    int32_t differences[9];
    for(uint8_t id=1u;id<=9u;++id)
        if(!guard_runtime_get_profile_pair_calibration(id,&means[id-1u],
                &mean_tolerances[id-1u],&differences[id-1u],
                &difference_tolerances[id-1u]))
            return false;
    means[1]=1000000u;
    differences[1]=0;
    return guard_runtime_set_profile_pair_calibrations_mask(
        2u,means,mean_tolerances,differences,difference_tolerances);
}

static bool start_ambiguous_runtime(AbvmVm *vm,uint32_t now) {
    return guard_runtime_init(vm)&&make_pair_profiles_ambiguous()&&
        guard_runtime_start(now);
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
    if(ok) {
        GuardRuntimeEvent event;
        uint16_t centers1[9]={0u,1200u},tolerances1[9]={0u,150u};
        uint16_t centers2[9]={0u,1100u},tolerances2[9]={0u,125u};
        uint16_t centers3[9]={0u,1000u},tolerances3[9]={0u,175u};
        ok=require(start_ambiguous_runtime(&vm,0u),
                   "runtime starts with overlapping BH candidates");
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,900u,true,1000u,10u);
            ok=require(guard_runtime_take_event(&event)&&
                       event.type==GUARD_EVENT_STATE&&event.profile_id==1u,
                       "2-of-3 selects P1 despite one P2 vote");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,20u),
                       "runtime restarts for P2 majority");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1200u,true,1100u,true,800u,30u);
            ok=require(guard_runtime_take_event(&event)&&
                       event.type==GUARD_EVENT_STATE&&event.profile_id==2u,
                       "2-of-3 selects P2 despite one P1 vote");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,40u),
                       "runtime restarts for split votes");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,1100u,false,0u,50u);
            ok=require(!guard_runtime_take_event(&event)&&
                       guard_runtime_active_profile()==0u,
                       "one vote per profile is not a majority");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,60u),
                       "runtime restarts with two healthy channels");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,900u,false,0u,70u);
            ok=require(guard_runtime_take_event(&event)&&
                       event.type==GUARD_EVENT_STATE&&event.profile_id==1u,
                       "two agreeing channels can decide without channel 3");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,80u),
                       "runtime restarts for single-channel rejection");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,false,0u,false,0u,90u);
            ok=require(!guard_runtime_take_event(&event)&&
                       guard_runtime_active_profile()==0u,
                       "one valid channel cannot decide");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,100u),
                       "runtime restarts for candidate restriction");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1600u,true,1500u,true,1400u,110u);
            ok=require(!guard_runtime_take_event(&event)&&
                       guard_runtime_active_profile()==0u,
                       "photocell majority cannot choose outside BH candidates");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(guard_runtime_start(120u),
                       "runtime restarts for BH1750 no-match");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,1250u,1250u,true,1000u,true,900u,true,800u,130u);
            ok=require(!guard_runtime_take_event(&event)&&
                       guard_runtime_active_profile()==0u,
                       "photocells cannot invent a missing BH candidate");
        }
        if(ok) {
            guard_runtime_stop();
            pair_snapshot.primary_lux_tenths=1000u;
            pair_snapshot.secondary_lux_tenths=1000u;
            ok=require(guard_runtime_start(140u),
                       "runtime restarts for unique BH1750 result");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,950u,1050u,true,1200u,true,1100u,true,1000u,150u);
            ok=require(guard_runtime_take_event(&event)&&
                       event.type==GUARD_EVENT_STATE&&event.profile_id==1u,
                       "unique BH1750 result overrides conflicting votes");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,160u),
                       "runtime restarts for partial channel calibration");
        }
        if(ok) {
            ok=require(guard_runtime_set_profile_photocell_triple_calibrations_mask(
                    2u,centers1,tolerances1,2u,centers2,tolerances2,2u,
                    centers3,tolerances3,0u),
                    "one candidate may lack channel 3 calibration");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,1100u,true,1000u,170u);
            ok=require(!guard_runtime_take_event(&event)&&
                       guard_runtime_active_profile()==0u,
                       "un-calibrated competitor makes channel 3 abstain");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,180u),
                       "runtime restarts for fresh two-channel subset");
        }
        if(ok) {
            photocell_sample_valid[0]=photocell_sample_valid[1]=
                photocell_sample_valid[2]=true;
            photocell_sample[0]=1000u;photocell_sample[1]=900u;
            photocell_sample[2]=1000u;
            photocell_age[0]=0u;photocell_age[1]=100u;
            photocell_age[2]=500u;
            pair_snapshot.primary_lux_tenths=957u;
            pair_snapshot.secondary_lux_tenths=1043u;
            guard_runtime_service(&vm,190u);
            ok=require(guard_runtime_take_event(&event)&&
                       event.type==GUARD_EVENT_STATE&&event.profile_id==1u,
                       "runtime picks the freshest coherent 2-channel subset");
        }
        if(ok) {
            guard_runtime_stop();
            ok=require(start_ambiguous_runtime(&vm,200u),
                       "runtime restarts for active-scene recovery");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,900u,true,800u,210u);
            ok=require(guard_runtime_take_event(&event)&&
                       event.type==GUARD_EVENT_STATE&&event.profile_id==1u,
                       "active-scene recovery setup nominates P1");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,900u,true,800u,310u);
            ok=require(guard_runtime_active_profile()==1u&&
                       guard_runtime_take_event(&event)&&event.profile_id==1u,
                       "active-scene recovery setup stabilizes P1");
        }
        if(ok) {
            ok=require(move_second_profile_away_from_primary_axis(),
                       "one BH1750 axis becomes uniquely informative");
        }
        if(ok) {
            ok=require(guard_runtime_unique_primary_profile(957u)==1u&&
                       guard_runtime_unique_secondary_profile(5000000u)!=1u&&
                       guard_runtime_profile_matches_photocell_channel(
                           1u,0u,1000u)&&
                       guard_runtime_profile_matches_photocell_channel(
                           1u,1u,900u)&&
                       guard_runtime_profile_matches_photocell_channel(
                           1u,2u,800u),
                       "only the primary axis supports active P1");
        }
        if(ok) {
            bool pair_match=false;
            for(uint8_t id=1u;id<=9u;++id)
                if(guard_runtime_profile_matches_pair(id,957u,5000000u))
                    pair_match=true;
            ok=require(!pair_match,"recovery input has no joint BH candidate");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,5000000u,true,1000u,true,900u,true,800u,310u);
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,5000000u,true,1000u,true,900u,true,800u,320u);
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,5000000u,true,1000u,true,900u,true,800u,330u);
            ok=require(guard_runtime_take_event(&event)&&
                       event.type==GUARD_EVENT_LIGHT_RANGE_RECOVERY&&
                       event.profile_id==1u&&
                       !strcmp(event.reason,"bh1750-out-of-range-paused")&&
                       guard_runtime_active_profile()==1u&&
                       guard_runtime_paused()&&
                       vm.status==ABVM_STATUS_PAUSED,
                       "three out-of-range samples pause without changing active profile")&&
                require(guard_runtime_light_range_recovery_pending()&&
                        !guard_runtime_resume(),
                        "manual resume is blocked during light-range recovery");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,5000000u,6000000u,true,1000u,true,900u,true,800u,340u);
            ok=require(!guard_runtime_take_event(&event)&&
                       guard_runtime_light_range_recovery_pending()&&
                       !guard_runtime_resume()&&
                       guard_runtime_active_profile()==1u,
                       "both BH axes out of range cannot recover from LDRs alone");
        }
        if(ok) {
            /* An in-range pair plus LDRs must not bypass the 12-sample stage. */
            for(uint32_t sample=0u;sample<11u;++sample)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,957u,1043u,true,1000u,true,900u,true,800u,
                    341u+sample);
            ok=require(guard_runtime_light_range_recovery_pending()&&
                       !guard_runtime_take_event(&event)&&
                       !guard_runtime_resume(),
                       "eleven in-range pairs cannot bypass stable learning");
            /* Missing LDR support breaks the sequence before the next test. */
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,false,0u,false,0u,false,0u,352u);
        }
        uint32_t saved_mean=0u,saved_mean_tolerance=0u;
        int32_t saved_difference=0;
        uint32_t saved_difference_tolerance=0u;
        if(ok) {
            ok=require(guard_runtime_get_profile_pair_calibration(
                    1u,&saved_mean,&saved_mean_tolerance,&saved_difference,
                    &saved_difference_tolerance),
                    "persistent P1 calibration is readable before recovery");
        }
        if(ok) {
            photocell_sample_valid[0]=photocell_sample_valid[1]=
                photocell_sample_valid[2]=true;
            photocell_sample[0]=1000u;photocell_sample[1]=900u;
            photocell_sample[2]=800u;
            photocell_age[0]=photocell_age[1]=photocell_age[2]=0u;
            pair_snapshot.primary_lux_tenths=957u;
            pair_snapshot.secondary_lux_tenths=1100u;
            pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=0u;
            guard_runtime_service(&vm,360u);
            for(uint32_t duplicate=1u;duplicate<=10u;++duplicate) {
                pair_snapshot.primary_age_ms=duplicate;
                pair_snapshot.secondary_age_ms=duplicate;
                guard_runtime_service(&vm,360u+duplicate);
            }
            for(uint32_t sample=1u;sample<=10u;++sample) {
                pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=0u;
                guard_runtime_service(&vm,400u+sample*10u);
            }
            ok=require(guard_runtime_light_range_recovery_pending()&&
                       !guard_runtime_take_event(&event)&&
                       !guard_runtime_profile_matches_pair(1u,957u,1100u),
                       "repeated sensor samples do not satisfy stable calibration");
        }
        if(ok) {
            pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=0u;
            guard_runtime_service(&vm,510u);
            ok=require(guard_runtime_light_range_recovery_pending()&&
                       guard_runtime_profile_matches_pair(1u,957u,1100u)&&
                       !guard_runtime_profile_matches_pair(1u,970u,1100u),
                       "temporary center preserves the saved healthy primary axis");
        }
        if(ok) {
            /* Both BH axes outside the original range must invalidate the
             * overlay, even when the LDR majority agrees. */
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,5000000u,6000000u,true,1000u,true,900u,true,800u,520u);
            ok=require(guard_runtime_light_range_recovery_pending()&&
                       !guard_runtime_take_event(&event)&&
                       !guard_runtime_profile_matches_pair(1u,957u,1100u),
                       "verification cannot use photocells without a BH axis");
        }
        if(ok) {
            for(uint32_t sample=0u;sample<12u;++sample)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,957u,1100u,true,1000u,true,900u,true,800u,
                    530u+sample);
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1100u,false,0u,false,0u,false,0u,542u);
            ok=require(guard_runtime_light_range_recovery_pending()&&
                       !guard_runtime_take_event(&event)&&
                       !guard_runtime_profile_matches_pair(1u,957u,1100u),
                       "verification also requires the photocell majority");
        }
        if(ok) {
            for(uint32_t sample=0u;sample<12u;++sample)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,957u,1100u,true,1000u,true,900u,true,800u,
                    550u+sample);
            for(uint32_t sample=0u;sample<7u;++sample)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,957u,1100u,true,1000u,true,900u,true,800u,
                    562u+sample);
            ok=require(guard_runtime_light_range_recovery_pending()&&
                       !guard_runtime_take_event(&event)&&
                       !guard_runtime_resume(),
                       "seven verification samples cannot resume");
        }
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1100u,true,1000u,true,900u,true,800u,569u);
            bool ready_event=guard_runtime_take_event(&event);
            ok=require(ready_event&&
                       event.type==GUARD_EVENT_LIGHT_RANGE_RECOVERY&&
                       !strcmp(event.reason,
                               "bh1750-range-recovered-auto-resume")&&
                       guard_runtime_light_range_recovery_pending()&&
                       guard_runtime_active_profile()==1u,
                       "corroborated stable recovery becomes ready without changing scene");
        }
        if(ok) {
            uint32_t saved_pc=vm.lanes[0].pc;
            uint32_t check_mean=0u,check_mean_tolerance=0u;
            int32_t check_difference=0;
            uint32_t check_difference_tolerance=0u;
            ok=require(guard_runtime_get_profile_pair_calibration(
                    1u,&check_mean,&check_mean_tolerance,&check_difference,
                    &check_difference_tolerance)&&
                       check_mean==saved_mean&&
                       check_mean_tolerance==saved_mean_tolerance&&
                       check_difference==saved_difference&&
                       check_difference_tolerance==saved_difference_tolerance,
                       "temporary recovery leaves persistent calibration unchanged")&&
                require(guard_runtime_resume()&&abvm_resume(&vm,570u)&&
                        vm.status==ABVM_STATUS_RUNNING&&
                        vm.lanes[0].pc==saved_pc&&
                        !guard_runtime_light_range_recovery_pending(),
                        "automatic recovery resumes the exact paused VM step")&&
                require(guard_runtime_active_profile()==1u,
                        "temporary overlay retains the active profile");
        }
        if(ok) {
            ok=require(guard_runtime_unique_primary_profile(957u)==1u&&
                       guard_runtime_unique_secondary_profile(1043u)==1u,
                       "both calibrated BH axes can support the active profile");
        }
        if(ok) {
            for(uint32_t sample=0u;sample<3u;++sample)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,5000000u,6000000u,true,1000u,true,900u,true,800u,
                    600u+sample);
            ok=require(guard_runtime_take_event(&event)&&
                       !strcmp(event.reason,"bh1750-out-of-range-paused"),
                       "second out-of-range episode pauses");
        }
        if(ok) {
            for(uint32_t sample=0u;sample<12u;++sample)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,957u,1043u,true,1000u,true,900u,true,800u,
                    610u+sample);
            ok=require(!guard_runtime_take_event(&event)&&
                       !guard_runtime_resume()&&
                       !guard_runtime_profile_matches_pair(1u,970u,1043u),
                       "both supporting axes keep their original centers");
            for(uint32_t sample=0u;sample<8u;++sample)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,957u,1043u,true,1000u,true,900u,true,800u,
                    622u+sample);
            ok=ok&&require(guard_runtime_take_event(&event)&&
                       !strcmp(event.reason,"bh1750-range-recovered-auto-resume"),
                       "both supporting axes can complete full 12 plus 8 recovery");
        }
    }
    if(ok) {
        GuardRuntimeEvent event;
        guard_runtime_stop();
        ok=require(start_ambiguous_runtime(&vm,700u),"restart for inverse recovery");
        if(ok) {
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,900u,true,800u,710u);
            (void)guard_runtime_take_event(&event);
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1043u,true,1000u,true,900u,true,800u,810u);
            (void)guard_runtime_take_event(&event);
            ok=require(move_second_profile_away_from_primary_axis(),"separate BH axes");
        }
        if(ok) {
            for(uint32_t i=0u;i<3u;++i)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,5000000u,1043u,true,1000u,true,900u,true,800u,820u+i);
            ok=require(guard_runtime_take_event(&event)&&
                event.type==GUARD_EVENT_LIGHT_RANGE_RECOVERY,"inverse recovery pauses");
        }
        if(ok) {
            for(uint32_t i=0u;i<11u;++i)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,900u,1043u,true,1000u,true,900u,true,800u,830u+i);
            /* The supporting axis changes; old samples cannot carry over. */
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,957u,1100u,true,1000u,true,900u,true,800u,841u);
            guard_runtime_observe_pair_with_triple_photocells(
                &vm,900u,1043u,true,1000u,true,900u,true,800u,842u);
            ok=require(!guard_runtime_profile_matches_pair(1u,900u,1043u),
                       "changing BH anchor resets recovery samples");
        }
        if(ok) {
            for(uint32_t i=1u;i<12u;++i)
                guard_runtime_observe_pair_with_triple_photocells(
                    &vm,900u,1043u,true,1000u,true,900u,true,800u,842u+i);
            ok=require(guard_runtime_profile_matches_pair(1u,900u,1043u)&&
                       !guard_runtime_profile_matches_pair(1u,900u,1070u),
                       "inverse recovery preserves the healthy secondary center");
        }
    }
    free(image);
    return ok?0:1;
}