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
 make_descriptor(); AbvmVm vm={0}; assert(guard_runtime_init(&vm));
 uint32_t x[9]={250u,260u,600u,2000u,3000u,4000u,5000u,6000u,7000u};
 uint32_t y[9]={500u,100u,510u,2000u,3000u,4000u,5000u,6000u,7000u};
 uint32_t n[9]={20u,20u,20u,20u,20u,20u,20u,20u,20u};
 /* Partial calibration: compare complete pairs, not each axis separately. */
 assert(guard_runtime_set_independent_calibrations_mask(7u,x,n,7u,y,n));
 assert(!guard_runtime_alpha_independent_ready());
 assert(guard_runtime_profile_matches_pair(1u,270u,500u));
 assert(!guard_runtime_profile_matches_pair(2u,270u,500u));
 /* The raw diagnostic still refuses incomplete calibration. This lab cannot
    rule out an uncaptured physical scene with identical readings. */
 assert(!guard_runtime_alpha_joint_probe(270u,500u));
 /* A missing axis on any captured row must not authorize any pair. */
 assert(guard_runtime_init(&vm));
 assert(guard_runtime_set_independent_calibrations_mask(7u,x,n,3u,y,n));
 assert(!guard_runtime_profile_matches_pair(1u,270u,500u));
 assert(guard_runtime_init(&vm));
 assert(guard_runtime_set_independent_calibrations_mask(7u,x,n,7u,y,n));
 pair_snapshot.primary_lux_tenths=270u;
 pair_snapshot.secondary_lux_tenths=500u;
 assert(guard_runtime_start(0u)); vm.status=ABVM_STATUS_RUNNING; vm.route_id=5u;
 guard_runtime_observe_pair(&vm,270u,500u,0u);
 guard_runtime_observe_pair(&vm,270u,500u,1u);
 assert(guard_runtime_active_profile()==1u);
 guard_runtime_service(&vm,1u); guard_runtime_service(&vm,1001u);
 assert(vm.status==ABVM_STATUS_RUNNING&&guard_runtime_running());
 guard_runtime_stop();vm.status=ABVM_STATUS_STOPPED;
 GuardRuntimeEvent ignored; while(guard_runtime_take_event(&ignored)){}
 /* Partial calibration must never let a one-axis-only match bypass the
    uncertainty interlock while the classifier itself rejects the pair. */
 pair_snapshot.primary_lux_tenths=250u;
 pair_snapshot.secondary_lux_tenths=99999u;
 assert(guard_runtime_start(0u));vm.status=ABVM_STATUS_RUNNING;vm.route_id=5u;
 guard_runtime_service(&vm,1u);guard_runtime_service(&vm,1001u);
 assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
 GuardRuntimeEvent partial_event;
 assert(guard_runtime_take_event(&partial_event));
 assert(partial_event.type==GUARD_EVENT_SENSOR_INTERLOCK);
 assert(!strcmp(partial_event.reason,"joint-sensors-unclear"));
 pair_snapshot.primary_lux_tenths=99999u;
 pair_snapshot.secondary_lux_tenths=500u;
 assert(guard_runtime_start(2000u));vm.status=ABVM_STATUS_RUNNING;
 guard_runtime_service(&vm,2001u);guard_runtime_service(&vm,3001u);
 assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
 assert(guard_runtime_take_event(&partial_event));
 assert(partial_event.type==GUARD_EVENT_SENSOR_INTERLOCK);
 pair_snapshot.primary_lux_tenths=250u;
 pair_snapshot.secondary_lux_tenths=500u;
 assert(guard_runtime_start(4000u));vm.status=ABVM_STATUS_RUNNING;
 guard_runtime_service(&vm,4001u);guard_runtime_service(&vm,5001u);
 assert(vm.status==ABVM_STATUS_RUNNING&&guard_runtime_running());
 guard_runtime_stop();vm.status=ABVM_STATUS_STOPPED;
 while(guard_runtime_take_event(&partial_event)){}
 pair_snapshot.primary_lux_tenths=1000u;
 pair_snapshot.secondary_lux_tenths=1000u;
 assert(guard_runtime_set_independent_calibrations_mask(0x1ffu,x,n,0x1ffu,y,n));
 assert(guard_runtime_alpha_independent_ready());
 /* Joint decision wins over spurious per-axis conflict. */
 assert(guard_runtime_unique_primary_profile(270u)==2u);
 assert(guard_runtime_unique_secondary_profile(500u)==1u);
 assert(guard_runtime_profile_matches_pair(1u,270u,500u));
 assert(!guard_runtime_profile_matches_pair(2u,270u,500u));
 assert(!guard_runtime_profile_matches_pair(1u,99999u,99999u));
 assert(guard_runtime_start(0u));
 guard_runtime_observe_pair(&vm,270u,500u,0u);
 guard_runtime_observe_pair(&vm,270u,500u,1u);
 assert(guard_runtime_active_profile()==1u);
 pair_snapshot.primary_lux_tenths=270u;pair_snapshot.secondary_lux_tenths=500u;
 vm.status=ABVM_STATUS_RUNNING;vm.route_id=5u;
 guard_runtime_service(&vm,1u);guard_runtime_service(&vm,1001u);
 assert(vm.status==ABVM_STATUS_RUNNING);
 /* A genuinely ambiguous pair must not retain previous scene: stop after
    1-second debounce, only on fresh input. */
 x[0]=100u;y[0]=200u;x[1]=100u;y[1]=150u;
 /* Reinitialize because the mask setter merges rather than clears rows. */
 assert(guard_runtime_init(&vm));
 assert(guard_runtime_set_independent_calibrations_mask(3u,x,n,3u,y,n));
 assert(!guard_runtime_alpha_independent_ready());
 assert(guard_runtime_start(1000u));vm.status=ABVM_STATUS_RUNNING;vm.route_id=5u;
 assert(guard_runtime_profile_matches_pair(1u,100u,200u));
 assert(guard_runtime_profile_matches_pair(2u,100u,150u));
 assert(!guard_runtime_profile_matches_pair(1u,100u,175u));
 assert(!guard_runtime_profile_matches_pair(2u,100u,175u));
 guard_runtime_observe_pair(&vm,100u,175u,1050u);
 assert(guard_runtime_active_profile()==0u);
 pair_snapshot.primary_lux_tenths=100u;pair_snapshot.secondary_lux_tenths=175u;
 guard_runtime_service(&vm,1100u);guard_runtime_service(&vm,2099u);
 assert(vm.status==ABVM_STATUS_RUNNING);
 pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=251u;
 guard_runtime_service(&vm,2100u);assert(vm.status==ABVM_STATUS_RUNNING);
 pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=0u;
 GuardRuntimeEvent e;while(guard_runtime_take_event(&e)) {}
 guard_runtime_service(&vm,2101u);
 assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
 assert(guard_runtime_take_event(&e)&&e.type==GUARD_EVENT_SENSOR_INTERLOCK);
 assert(!strcmp(e.reason,"joint-sensors-unclear"));
 /* Unknown inputs are not assigned to a nearest profile. */
 assert(guard_runtime_start(3000u));vm.status=ABVM_STATUS_RUNNING;
 pair_snapshot.primary_lux_tenths=pair_snapshot.secondary_lux_tenths=99999u;
 guard_runtime_service(&vm,3000u);guard_runtime_service(&vm,4000u);
 assert(vm.status==ABVM_STATUS_STOPPED);
 assert(guard_runtime_take_event(&e)&&!strcmp(e.reason,"joint-sensors-unclear"));
 puts("PASS: experimental joint Guard decision, debounce and fail-closed tests");
 return 0;
}
