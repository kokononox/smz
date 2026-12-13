#if !defined(ABVM_ALPHA_MODE) || ABVM_ALPHA_MODE != 1
#error "This smoke test must be compiled with ABVM_ALPHA_MODE=1"
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "guard_runtime.h"
#include "light_sensor.h"

#define PROFILE_COUNT 9u
#define PROFILE_SIZE_V8 96u
#define DESCRIPTOR_SIZE (8u+PROFILE_COUNT*PROFILE_SIZE_V8)

static uint8_t descriptor[DESCRIPTOR_SIZE];
static LightSensorSnapshot pair_snapshot={
    .primary_valid=true,.secondary_present=true,.secondary_valid=true,
    .primary_lux_tenths=1000u,.primary_age_ms=0u,
    .secondary_lux_tenths=1000u,.secondary_age_ms=0u
};

static void put_u16(uint8_t *p,uint16_t value) {
    p[0]=(uint8_t)value;p[1]=(uint8_t)(value>>8);
}
static void put_u32(uint8_t *p,uint32_t value) {
    p[0]=(uint8_t)value;p[1]=(uint8_t)(value>>8);
    p[2]=(uint8_t)(value>>16);p[3]=(uint8_t)(value>>24);
}
static void make_descriptor(void) {
    memset(descriptor,0,sizeof(descriptor));
    descriptor[0]=8u;descriptor[1]=PROFILE_COUNT;
    descriptor[2]=0u;descriptor[3]=1u;
    put_u32(descriptor+4u,1000u);
    for(uint8_t id=1u;id<=PROFILE_COUNT;++id) {
        uint8_t *item=descriptor+8u+(uint32_t)(id-1u)*PROFILE_SIZE_V8;
        item[0]=id;item[1]=id;
        put_u16(item+2u,(uint16_t)(100u+id));
        put_u32(item+4u,0u);put_u32(item+8u,1000000u);
        put_u32(item+12u,0u);put_u32(item+16u,0u);
        put_u32(item+20u,0u);
        item[24]=0u;item[25]=100u;item[26]=0u;item[27]=0u;
        uint8_t *axes=item+76u;
        uint32_t legacy_mean=id==2u?2200u:4000u+(uint32_t)id*100u;
        int32_t legacy_difference=id==2u?100:0;
        put_u32(axes,legacy_mean);put_u32(axes+4u,100u);
        put_u32(axes+8u,(uint32_t)legacy_difference);
        put_u32(axes+12u,100u);
        put_u16(axes+16u,0u);put_u16(axes+18u,150u);
    }
}

int abvm_find_constant(const AbvmVm *vm,uint8_t kind,uint16_t *constant_id,
                       const uint8_t **payload,uint32_t *size) {
    (void)vm;
    if(kind!=ABVM_CONST_GUARD||!constant_id||!payload||!size)return 0;
    *constant_id=1u;*payload=descriptor;*size=sizeof(descriptor);return 1;
}
int abvm_start_route(AbvmVm *vm,uint16_t route_id,uint32_t now) {
    (void)vm;(void)route_id;(void)now;return 1;
}
int abvm_interrupt_route(AbvmVm *vm,uint16_t route_id,uint32_t now) {
    (void)vm;(void)route_id;(void)now;return 1;
}
int abvm_replace_interrupt_route(AbvmVm *vm,uint16_t route_id,uint32_t now) {
    (void)vm;(void)route_id;(void)now;return 1;
}
int abvm_pause(AbvmVm *vm,uint32_t now) {(void)vm;(void)now;return 1;}
void abvm_stop(AbvmVm *vm,uint32_t now) {(void)now;vm->status=ABVM_STATUS_STOPPED;}
bool light_sensor_latest_pair(LightSensorSnapshot *snapshot,uint32_t now) {
    (void)now;if(!snapshot)return false;*snapshot=pair_snapshot;return true;
}
bool light_sensor_latest(uint32_t *lux,uint32_t *age,uint32_t now) {
    (void)lux;(void)age;(void)now;return false;
}
bool photocell_sensor_latest(uint16_t *adc,uint32_t *mv,uint32_t *age,
                             uint32_t now) {
    (void)adc;(void)mv;(void)age;(void)now;return false;
}
bool photocell_sensor_latest_second(uint16_t *adc,uint32_t *mv,uint32_t *age,
                                    uint32_t now) {
    (void)adc;(void)mv;(void)age;(void)now;return false;
}

int main(void) {
    make_descriptor();
    AbvmVm vm={0};
    assert(guard_runtime_init(&vm));
    assert(guard_runtime_dual_sensor_enabled());
    assert(!guard_runtime_photocell_enabled());
    assert(guard_runtime_dual_sensor_ready(0u));

    /* Legacy ellipse never creates an independent calibration or match. */
    assert(!guard_runtime_alpha_independent_ready());
    assert(guard_runtime_independent_calibration_mask(false)==0u);
    assert(guard_runtime_independent_axis_matches(false,1000u)==0u);
    assert(guard_runtime_start(0u));
    assert(!guard_runtime_profile_matches_pair(1u,1000u,1000u));
    guard_runtime_stop();

    uint32_t centers1[PROFILE_COUNT],tolerances1[PROFILE_COUNT];
    uint32_t centers2[PROFILE_COUNT],tolerances2[PROFILE_COUNT];
    for(uint8_t i=0u;i<PROFILE_COUNT;++i) {
        centers1[i]=centers2[i]=i==0u?1000u:
            (i==1u?1200u:3000u+(uint32_t)i*1000u);
        tolerances1[i]=tolerances2[i]=i<2u?200u:100u;
    }
    assert(guard_runtime_set_independent_calibrations_mask(0x001fu,
        centers1,tolerances1,0x001fu,centers2,tolerances2));
    assert(!guard_runtime_alpha_independent_ready());
    assert(guard_runtime_start(1u));
    assert(guard_runtime_profile_matches_pair(1u,1000u,1000u));
    assert(!guard_runtime_profile_matches_pair(1u,1000u,999999u));
    assert(!guard_runtime_profile_matches_pair(1u,1000u,1200u));
    assert(!guard_runtime_profile_matches_pair(2u,1000u,1200u));
    assert(!guard_runtime_profile_matches_pair(6u,8000u,8000u));
    guard_runtime_stop();
    assert(guard_runtime_set_independent_calibrations_mask(0x01ffu,
        centers1,tolerances1,0x01ffu,centers2,tolerances2));
    assert(guard_runtime_alpha_independent_ready());
    assert(guard_runtime_start(1u));
    assert(guard_runtime_unique_primary_profile(1099u)==1u);
    assert(guard_runtime_unique_primary_profile(1100u)==0u);
    assert(guard_runtime_unique_primary_profile(1101u)==2u);
    assert(guard_runtime_independent_axis_matches(false,1100u)==0u);

    /* The legacy ellipse uniquely recognizes P2 for this pair, while the
     * independent sensors uniquely disagree (P1 vs P2). Alpha must stay unknown. */
    for(uint8_t i=0u;i<2u;++i)
        guard_runtime_observe_pair_with_photocells(
            &vm,1050u,1150u,true,1100u,true,2100u,10u+i);
    assert(guard_runtime_active_profile()==0u);

    /* Active route + persistent unclear pair: abort, including routes normally
     * exempt from scene changes. An isolated transient must not abort. */
    guard_runtime_stop();
    pair_snapshot.primary_lux_tenths=pair_snapshot.secondary_lux_tenths=999999u;
    pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=0u;
    vm.status=ABVM_STATUS_RUNNING;vm.route_id=5u;
    assert(guard_runtime_start(100u));
    guard_runtime_service(&vm,100u);
    guard_runtime_service(&vm,1099u);
    assert(vm.status==ABVM_STATUS_RUNNING);
    pair_snapshot.primary_lux_tenths=pair_snapshot.secondary_lux_tenths=1000u;
    guard_runtime_service(&vm,1100u);
    assert(vm.status==ABVM_STATUS_RUNNING);
    pair_snapshot.primary_lux_tenths=pair_snapshot.secondary_lux_tenths=999999u;
    guard_runtime_service(&vm,1200u);
    pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=251u;
    guard_runtime_service(&vm,2200u); /* old pair must not establish a trip */
    assert(vm.status==ABVM_STATUS_RUNNING);
    pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=0u;
    guard_runtime_service(&vm,2201u);
    GuardRuntimeEvent e;
    assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
    assert(guard_runtime_take_event(&e)&&e.type==GUARD_EVENT_SENSOR_INTERLOCK);
    assert(!strcmp(e.reason,"both-sensors-unclear"));

    /* Contradictory unique profiles trip; one unclear axis alone does not. */
    pair_snapshot.primary_lux_tenths=1000u;pair_snapshot.secondary_lux_tenths=999999u;
    vm.status=ABVM_STATUS_RUNNING;vm.route_id=8u;
    assert(guard_runtime_start(3000u));
    guard_runtime_service(&vm,3000u);guard_runtime_service(&vm,5000u);
    assert(vm.status==ABVM_STATUS_RUNNING);
    pair_snapshot.secondary_lux_tenths=1200u;
    guard_runtime_service(&vm,5100u);guard_runtime_service(&vm,6100u);
    assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
    assert(guard_runtime_take_event(&e)&&e.type==GUARD_EVENT_SENSOR_INTERLOCK);
    assert(!strcmp(e.reason,"sensor-profile-conflict"));

    /* Cycle-owned routes can execute with Guard stopped: they are not exempt. */
    guard_runtime_stop();
    pair_snapshot.primary_lux_tenths=pair_snapshot.secondary_lux_tenths=999999u;
    vm.status=ABVM_STATUS_RUNNING;vm.route_id=3u;
    guard_runtime_service(&vm,7000u);guard_runtime_service(&vm,8000u);
    assert(vm.status==ABVM_STATUS_STOPPED);
    assert(guard_runtime_take_event(&e)&&e.type==GUARD_EVENT_SENSOR_INTERLOCK);
    assert(!strcmp(e.reason,"both-sensors-unclear"));

    puts("Alpha Guard: independent-axis gating and sensor interlock passed");
    return 0;
}