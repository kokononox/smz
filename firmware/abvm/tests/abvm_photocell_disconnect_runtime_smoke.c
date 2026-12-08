#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"
#include "optical_return_window.h"

#include <stdio.h>
#include <stdlib.h>

static LightSensorSnapshot light_pair = {
    .primary_valid = true,
    .secondary_present = true,
    .secondary_valid = true,
    .primary_lux_tenths = 10000u,
    .primary_age_ms = 0u,
    .secondary_lux_tenths = 10000u,
    .secondary_age_ms = 0u,
};
static uint16_t photocell_adc[3] = {500u, 500u, 500u};
static uint32_t photocell_sample_at[3] = {1000u, 1000u, 1000u};
static bool photocell_valid[3] = {true, true, true};

bool light_sensor_latest(uint32_t *lux_tenths, uint32_t *age_ms,
                         uint32_t now) {
    (void)lux_tenths;
    (void)age_ms;
    (void)now;
    return false;
}

bool light_sensor_latest_pair(LightSensorSnapshot *snapshot, uint32_t now) {
    (void)now;
    if (!snapshot) return false;
    *snapshot = light_pair;
    return true;
}

static bool photocell_latest(uint8_t channel, uint16_t *adc_raw,
                             uint32_t *millivolts, uint32_t *age_ms,
                             uint32_t now) {
    if (channel > 2u || !photocell_valid[channel] || !adc_raw ||
        !millivolts || !age_ms ||
        (uint32_t)(now - photocell_sample_at[channel]) > 1000u)
        return false;
    *adc_raw = photocell_adc[channel];
    *millivolts = 0u;
    *age_ms = now - photocell_sample_at[channel];
    return true;
}

bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now) {
    return photocell_latest(0u, adc_raw, millivolts, age_ms, now);
}

bool photocell_sensor_latest_second(uint16_t *adc_raw, uint32_t *millivolts,
                                    uint32_t *age_ms, uint32_t now) {
    return photocell_latest(1u, adc_raw, millivolts, age_ms, now);
}

bool photocell_sensor_latest_third(uint16_t *adc_raw, uint32_t *millivolts,
                                   uint32_t *age_ms, uint32_t now) {
    return photocell_latest(2u, adc_raw, millivolts, age_ms, now);
}

static int require(bool condition, const char *message) {
    if (!condition)
        fprintf(stderr, "ABVM photocell disconnect smoke failure: %s\n",
                message);
    return condition;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) return 2;
    FILE *file = fopen(argv[1], "rb");
    if (!file) return 2;
    fseek(file, 0, SEEK_END);
    long length = ftell(file);
    rewind(file);
    uint8_t *image = malloc((size_t)length);
    if (!image || fread(image, 1, (size_t)length, file) != (size_t)length)
        return 2;
    fclose(file);

    AbvmVm vm;
    uint8_t bad_channel = 0u;
    uint16_t bad_adc = 0u;
    bool ok = require(abvm_init(&vm, image, (size_t)length), "ABP image") &&
        require(guard_runtime_init(&vm), "v10 descriptor") &&
        require(guard_runtime_photocell_threshold_enabled(),
                "threshold policy enabled") &&
        require(guard_runtime_photocell_disconnect_threshold() == 40u,
                "threshold value") &&
        require(!guard_runtime_photocell_tripped(), "initially untripped");

    if (argc == 3) {
        GuardOpticalSnapshot snap;
        ok = ok && require(guard_runtime_start(1000u), "partial Guard starts") &&
             require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                     GUARD_RETURN_SCENE_UNAVAILABLE,
                     "missing BH profile calibration cannot be treated as no match");
        free(image);
        return ok ? 0 : 1;
    }

    if (ok) {
        GuardOpticalSnapshot before_start;
        ok = require(!guard_runtime_capture_optical_snapshot(1000u,100u,30u,&before_start),
                     "capture cannot be used while Guard is stopped");
    }

    photocell_adc[1] = 39u;
    if (ok) {
        ok = require(!guard_runtime_photocells_ready(
                         1000u, &bad_channel, &bad_adc),
                     "startup rejects a below-threshold reading") &&
             require(bad_channel == 2u && bad_adc == 39u,
                     "startup reports the failing channel/value") &&
             require(!guard_runtime_start(1000u),
                     "Guard start remains blocked");
    }

    photocell_adc[1] = 500u;
    if (ok) {
        ok = require(guard_runtime_photocells_ready(
                         1000u, &bad_channel, &bad_adc),
                     "all sensors pass startup check") &&
             require(guard_runtime_start(1000u), "Guard starts") &&
             require(abvm_start_route(&vm, 8u, 1000u),
                     "macro route starts");
    }

    /* Verify every public RAM calibration mutation invalidates a token, even
     * on an identical write. Failed mutations do not invalidate it. */
    if (ok) {
        uint32_t epoch=0u,next=0u,means[9],mt[9],dt[9]; int32_t diffs[9];
        uint16_t c1[9]={1000u},c2[9]={900u},c3[9]={800u};
        uint16_t t1[9]={150u},t2[9]={125u},t3[9]={175u};
        ok=require(guard_runtime_calibration_epoch(&epoch),"initial Guard epoch") &&
           require(!guard_runtime_set_profile_photocell_centers_mask(0u,c1) &&
                   guard_runtime_calibration_epoch(&next) && next==epoch,
                   "failed mutation leaves epoch unchanged");
#define CHECK_EPOCH(expr, msg) do { \
        if(ok) {ok=require((expr),msg) && require(guard_runtime_calibration_epoch(&next) && \
                      next==epoch+1u,"successful setter advances epoch");epoch=next;} \
    } while(0)
        CHECK_EPOCH(guard_runtime_set_profile_photocell_centers_mask(1u,c1),"first photocell setter");
        CHECK_EPOCH(guard_runtime_set_profile_photocell2_calibrations_mask(1u,c2,t2),"second photocell setter");
        CHECK_EPOCH(guard_runtime_set_profile_photocell_pair_calibrations_mask(1u,c1,t1,c2,t2),"paired photocell setter");
        CHECK_EPOCH(guard_runtime_set_profile_photocell_triple_calibrations_mask(
                    1u,c1,t1,1u,c2,t2,1u,c3,t3,1u),"triple photocell setter");
        CHECK_EPOCH(guard_runtime_set_profile_photocell_tolerances_mask(1u,t1),"photocell tolerance setter");
        for(unsigned i=0;i<9;i++)
            ok=ok && require(guard_runtime_get_profile_pair_calibration((uint8_t)(i+1),
                 &means[i],&mt[i],&diffs[i],&dt[i]),"read pair for epoch test");
        CHECK_EPOCH(guard_runtime_set_profile_pair_calibrations_mask(1u,means,mt,diffs,dt),"pair calibration setter");
        CHECK_EPOCH(guard_runtime_set_profile_pair_centers_mask(1u,means,diffs),"pair centers mask setter");
        CHECK_EPOCH(guard_runtime_set_profile_pair_centers(1u,means[0],diffs[0]),"pair centers setter");
        OpticalReturnWindow w; uint32_t ts[5]={1000u,1000u,1000u,1000u,1000u};
        ok=ok && require(optical_return_init(&w,1u,1u,epoch,2u,50u,100u,200u),"epoch window init") &&
           require(optical_return_observe(&w,1u,1u,epoch,1000u,ts,0x1fu,true,true,false)==
                   OPTICAL_RETURN_WAIT,"initial epoch accepted");
        CHECK_EPOCH(guard_runtime_set_profile_photocell_centers_mask(1u,c1),"same calibration reapply");
        ok=ok && require(optical_return_observe(&w,1u,1u,epoch,1000u,ts,0x1fu,true,true,false)==
                   OPTICAL_RETURN_CONTEXT_CHANGED,"actual RAM edit latches context change") &&
           require(optical_return_observe(&w,1u,1u,w.calibration_generation,1000u,ts,0x1fu,true,true,false)==
                   OPTICAL_RETURN_CONTEXT_CHANGED,"old epoch cannot unlock window");
        CHECK_EPOCH(guard_runtime_init(&vm),"Guard reinitialization advances epoch");
#undef CHECK_EPOCH
        ok=ok && require(guard_runtime_start(1000u),"restart Guard after epoch tests");
    }

    /* Capture actual per-sensor ages without changing Guard/VM state. This
     * exercises the real Guard reader and the existing return-window helper,
     * but uses synthetic classification; production resume stays disabled. */
    if (ok) {
        GuardOpticalSnapshot snap;
        OpticalReturnWindow w;
        light_pair.primary_age_ms=20u;
        light_pair.secondary_age_ms=30u;
        photocell_sample_at[0]=990u; photocell_sample_at[1]=980u;
        photocell_sample_at[2]=970u;
        ok = require(guard_runtime_capture_optical_snapshot(1000u,100u,30u,&snap),
                     "fresh five-channel snapshot") &&
             require(snap.lux_tenths[0]==10000u && snap.photocell_adc[2]==500u &&
                     snap.sample_at[0]==980u && snap.sample_at[1]==970u &&
                     snap.sample_at[2]==990u && snap.sample_at[4]==970u,
                     "capture preserves channel values and individual timestamps") &&
             require(optical_return_init(&w,1u,1u,1u,2u,50u,100u,200u),
                     "return window initializes") &&
             require(optical_return_observe(&w,1u,1u,1u,1000u,snap.sample_at,
                     0x1fu,true,true,false)==OPTICAL_RETURN_WAIT,
                     "first captured sample starts window") &&
             require(optical_return_observe(&w,1u,1u,1u,1001u,snap.sample_at,
                     0x1fu,true,true,false)==OPTICAL_RETURN_WAIT && w.count==1u,
                     "repeated real snapshot is not counted");
        if(ok) {
            photocell_sample_at[0]=1040u; photocell_sample_at[1]=1030u;
            photocell_sample_at[2]=1020u;
            ok = require(guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                         "new five-channel snapshot") &&
                 require(optical_return_observe(&w,1u,1u,1u,1050u,snap.sample_at,
                         0x1fu,true,true,false)==OPTICAL_RETURN_STABLE,
                         "distinct snapshots complete test window");
        }
        if(ok) {
            photocell_sample_at[2]=1010u;
            ok = require(guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                         "cross-sensor skew boundary is inclusive");
            photocell_sample_at[2]=1009u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap) &&
                         snap.sample_at[0]==0u && snap.lux_tenths[0]==0u,
                         "cross-sensor skew rejects and clears output");
            photocell_sample_at[2]=1020u;
            photocell_valid[2]=false;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "missing photocell rejected");
            photocell_valid[2]=true;
            light_pair.secondary_valid=false;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "missing BH rejected");
            light_pair.secondary_valid=true;
            light_pair.secondary_present=false;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "absent BH rejected even if valid flag is inconsistent");
            light_pair.secondary_present=true;
            photocell_adc[0]=4096u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "out-of-range ADC rejected");
            photocell_adc[0]=500u;
            light_pair.primary_age_ms=101u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "old BH rejected");
            light_pair.primary_age_ms=20u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,1001u,30u,&snap) &&
                               !guard_runtime_capture_optical_snapshot(1050u,100u,251u,&snap),
                               "invalid bounds rejected");
            light_pair.primary_age_ms=8u; light_pair.secondary_age_ms=7u;
            photocell_sample_at[0]=UINT32_MAX-9u;
            photocell_sample_at[1]=0u; photocell_sample_at[2]=1u;
            ok = ok && require(guard_runtime_capture_optical_snapshot(5u,100u,30u,&snap) &&
                               snap.sample_at[0]==UINT32_MAX-2u &&
                               snap.sample_at[2]==UINT32_MAX-9u &&
                               snap.sample_at[3]==0u,
                               "timestamps survive uint32 wrap");
        }
        light_pair.primary_age_ms=light_pair.secondary_age_ms=0u;
        for (unsigned channel=0u;channel<3u;channel++) photocell_sample_at[channel]=1000u;
    }

    /* Real Guard calibration + fresh sensor snapshot, diagnostic only. None of
     * these results changes the VM or approves a resume. */
    if (ok) {
        GuardOpticalSnapshot snap;
        light_pair.primary_lux_tenths=950u; light_pair.secondary_lux_tenths=1050u;
        photocell_adc[0]=1000u; photocell_adc[1]=900u; photocell_adc[2]=800u;
        ok=require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                   GUARD_RETURN_SCENE_PREVIOUS,"paired and three LDRs match previous") &&
           require(vm.status==ABVM_STATUS_RUNNING && !guard_runtime_paused(),
                   "diagnostic never changes VM or Guard state");
        /* Feed the real classifier output to the window in a host test only.
         * Bank/generation, independent faults and timing are test fixtures, not
         * live interlocks, and this cannot resume the VM. */
        OpticalReturnWindow window;
        ok=ok && require(optical_return_init(&window,1u,1u,1u,2u,50u,100u,200u),
                         "diagnostic return test window initializes");
        GuardReturnScene scene=guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap);
        ok=ok && require(optical_return_observe(&window,1u,1u,1u,1000u,snap.sample_at,
                         0x1fu,scene==GUARD_RETURN_SCENE_PREVIOUS,
                         scene==GUARD_RETURN_SCENE_PREVIOUS,false)==OPTICAL_RETURN_WAIT,
                         "classified first snapshot begins return window");
        for(unsigned i=0;i<3;i++)photocell_sample_at[i]=1050u;
        scene=guard_runtime_assess_return_scene(1u,1050u,100u,30u,&snap);
        ok=ok && require(optical_return_observe(&window,1u,1u,1u,1050u,snap.sample_at,
                         0x1fu,scene==GUARD_RETURN_SCENE_PREVIOUS,
                         scene==GUARD_RETURN_SCENE_PREVIOUS,false)==OPTICAL_RETURN_STABLE,
                         "second fresh classified snapshot completes test window") &&
           require(vm.status==ABVM_STATUS_RUNNING,"test window cannot change VM state");
        for(unsigned i=0;i<3;i++)photocell_sample_at[i]=1000u;
        photocell_adc[0]=1150u; photocell_adc[1]=1025u; photocell_adc[2]=2000u;
        ok=ok && require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                   GUARD_RETURN_SCENE_PREVIOUS,"two inclusive raw LDR boundaries support previous");
        photocell_adc[1]=1026u;
        ok=ok && require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                   GUARD_RETURN_SCENE_AMBIGUOUS,"one LDR is insufficient");
        light_pair.primary_lux_tenths=1500u; light_pair.secondary_lux_tenths=1500u;
        photocell_adc[0]=1200u; photocell_adc[1]=1100u; photocell_adc[2]=1000u;
        ok=ok && require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                   GUARD_RETURN_SCENE_OTHER,"different uniquely supported known profile");
        light_pair.primary_lux_tenths=950u; light_pair.secondary_lux_tenths=1050u;
        photocell_adc[0]=1000u; photocell_adc[1]=900u; photocell_adc[2]=800u;
        uint32_t means[9]={0}, mt[9]={0}, dt[9]={0}; int32_t diffs[9]={0};
        for(unsigned i=0;i<9;i++)
            ok=ok && require(guard_runtime_get_profile_pair_calibration((uint8_t)(i+1),
                &means[i],&mt[i],&diffs[i],&dt[i]),"read pair calibration");
        means[1]=means[0]; mt[1]=mt[0]; diffs[1]=diffs[0]; dt[1]=dt[0];
        photocell_adc[0]=1100u; photocell_adc[1]=1000u; photocell_adc[2]=900u;
        ok=ok && require(guard_runtime_set_profile_pair_calibrations_mask(2u,means,mt,diffs,dt),
                   "make pair candidates overlap") &&
           require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                   GUARD_RETURN_SCENE_AMBIGUOUS,
                   "two raw LDR intervals overlap for competing pair candidates");
        uint16_t c1[9]={1000u},t1[9]={150u},c2[9]={900u},t2[9]={125u},
                 c3[9]={800u},t3[9]={175u};
        ok=ok && require(guard_runtime_set_profile_photocell_triple_calibrations_mask(
                   1u,c1,t1,1u,c2,t2,0u,c3,t3,1u),"remove candidate calibration") &&
           require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                   GUARD_RETURN_SCENE_UNAVAILABLE,"missing candidate LDR calibration is unknown");
        photocell_valid[0]=false;
        ok=ok && require(guard_runtime_assess_return_scene(1u,1000u,100u,30u,&snap)==
                   GUARD_RETURN_SCENE_UNAVAILABLE && snap.lux_tenths[0]==0u,
                   "missing sensor fails closed and clears snapshot");
        photocell_valid[0]=true;
        ok=ok && require(guard_runtime_init(&vm) && guard_runtime_start(1000u),
                   "restore original calibration and Guard state after diagnostic tests");
        light_pair.primary_lux_tenths=light_pair.secondary_lux_tenths=10000u;
        photocell_adc[0]=photocell_adc[1]=photocell_adc[2]=500u;
    }

    uint32_t now = 1000u;
    for (uint8_t sample = 0u; ok && sample < 7u; ++sample) {
        now += 25u;
        photocell_adc[1] = 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel)
            photocell_sample_at[channel] = now;
        guard_runtime_service(&vm, now);
        ok = require(!guard_runtime_photocell_tripped() &&
                     vm.status == ABVM_STATUS_RUNNING,
                     "fewer than 8 low samples do not pause the macro");
    }
    if (ok) {
        now += 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel)
            photocell_sample_at[channel] = now;
        guard_runtime_service(&vm, now);
        GuardRuntimeEvent event;
        ok = require(guard_runtime_photocell_tripped(),
                     "8th low sample trips the connection policy") &&
             require(vm.status == ABVM_STATUS_PAUSED,
                     "trip pauses the macro") &&
             require(guard_runtime_take_event(&event) &&
                     event.type == GUARD_EVENT_PHOTOCELL_TRIPPED &&
                     event.context == 2u && event.lux_tenths == 25u,
                     "trip event identifies channel and ADC reading") &&
             require(!guard_runtime_photocells_recovered(),
                     "trip requires sensor recovery") &&
             require(!guard_runtime_resume(),
                     "resume is blocked before recovery");
    }

    for (uint8_t sample = 0u; ok && sample < 7u; ++sample) {
        now += 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel) {
            photocell_adc[channel] = 500u;
            photocell_sample_at[channel] = now;
        }
        guard_runtime_service(&vm, now);
        ok = require(!guard_runtime_photocells_recovered(),
                     "7 good samples are not enough to resume");
    }
    if (ok) {
        now += 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel)
            photocell_sample_at[channel] = now;
        guard_runtime_service(&vm, now);
        ok = require(guard_runtime_photocells_recovered(),
                     "all three sensors need 8 fresh good samples") &&
             require(abvm_resume(&vm, now) &&
                     guard_runtime_resume() &&
                     vm.status == ABVM_STATUS_RUNNING &&
                     !guard_runtime_photocell_tripped(),
                     "manual resume succeeds after recovery");
    }
    if (ok) {
        now += 25u;
        photocell_valid[0] = false;
        guard_runtime_photocell_safety_service(&vm, now);
        GuardRuntimeEvent event;
        ok = require(guard_runtime_photocell_tripped() &&
                     vm.status == ABVM_STATUS_PAUSED,
                     "stale photocell data fails closed while running") &&
             require(guard_runtime_take_event(&event) &&
                     event.type == GUARD_EVENT_PHOTOCELL_TRIPPED &&
                     event.context == 1u && event.lux_tenths == UINT16_MAX,
                     "stale-data event identifies the channel") &&
             require(!guard_runtime_photocells_recovered() &&
                     !guard_runtime_resume(),
                     "stale channel also blocks resume");
    }

    free(image);
    return ok ? 0 : 1;
}