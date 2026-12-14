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
static bool pair_available=true;
bool light_sensor_latest_pair(LightSensorSnapshot *snapshot,uint32_t now) {
    (void)now;if(!snapshot||!pair_available)return false;*snapshot=pair_snapshot;return true;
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


static void snapshot(uint32_t a,uint32_t b) {
 pair_snapshot=(LightSensorSnapshot){.primary_valid=true,.secondary_present=true,.secondary_valid=true,
 .primary_lux_tenths=a,.secondary_lux_tenths=b,.primary_age_ms=0u,.secondary_age_ms=0u};
}
static void setup(AbvmVm *vm,uint16_t mask) {
 make_descriptor();memset(vm,0,sizeof(*vm));assert(guard_runtime_init(vm));
 uint32_t x[9]={100u,500u,900u,1300u,1700u,2100u,2500u,2900u,3300u};
 uint32_t y[9]={200u,600u,1000u,1400u,1800u,2200u,2600u,3000u,3400u};
 uint32_t n[9]={20u,20u,20u,20u,20u,20u,20u,20u,20u};
 if(mask)assert(guard_runtime_set_independent_calibrations_mask(mask,x,n,mask,y,n));
}
static void denied_both(void) {
 assert(!guard_runtime_start(0u));assert(!guard_runtime_running());
 assert(!guard_runtime_start_after_restart(0u));assert(!guard_runtime_running());
}
int main(void) {
 AbvmVm vm;setup(&vm,0x1ffu);
 snapshot(99999u,99999u);denied_both();
 snapshot(100u,200u);pair_available=false;denied_both();pair_available=true;
 snapshot(300u,400u);denied_both(); /* midpoint */
 snapshot(100u,200u);pair_snapshot.primary_valid=false;denied_both();
 snapshot(100u,200u);pair_snapshot.secondary_valid=false;denied_both();
 snapshot(100u,200u);pair_snapshot.secondary_present=false;denied_both();
 snapshot(100u,200u);pair_snapshot.primary_age_ms=251u;denied_both();
 snapshot(100u,200u);pair_snapshot.secondary_age_ms=251u;denied_both();
 snapshot(100u,200u);pair_snapshot.primary_age_ms=250u;pair_snapshot.secondary_age_ms=250u;
 assert(guard_runtime_start(0u));guard_runtime_stop();
 snapshot(100u,200u);assert(guard_runtime_start_after_restart(0u));guard_runtime_stop();
 snapshot(500u,600u);assert(guard_runtime_start(0u));guard_runtime_stop();
 /* Missing unrelated profile does not itself force all-nine calibration.
    Both axes must be within the selected pair's raw tolerances. */
 setup(&vm,0x0ffu);snapshot(100u,200u);assert(guard_runtime_start(0u));guard_runtime_stop();
 snapshot(99999u,99999u);denied_both();
 setup(&vm,0u);snapshot(100u,200u);denied_both();
 /* Primary matches another known profile, but the complete pair and raw
    tolerances uniquely identify profile 1. Both start APIs and the scene
    recheck must use the same guarded pair decision. */
 setup(&vm,0u);
 uint32_t x[9]={100u,110u},y[9]={200u,400u},n[9]={20u,20u};
 assert(guard_runtime_set_independent_calibrations_mask(3u,x,n,3u,y,n));
 snapshot(110u,200u);
 assert(guard_runtime_unique_primary_profile(110u)==2u);
 assert(guard_runtime_profile_matches_pair(1u,110u,200u));
 assert(guard_runtime_alpha_lab_scene_ready(0u));
 assert(guard_runtime_start(0u));guard_runtime_stop();
 assert(guard_runtime_start_after_restart(0u));guard_runtime_stop();
 /* Joint decision alone does not override the tight raw tolerance. */
 snapshot(125u,200u);assert(guard_runtime_profile_matches_pair(1u,125u,200u));
 assert(!guard_runtime_alpha_lab_scene_ready(0u));denied_both();
 snapshot(110u,200u);pair_snapshot.secondary_age_ms=251u;denied_both();
 /* The partial setter merges; reset before creating unequal masks. */
 setup(&vm,0u);
 assert(guard_runtime_set_independent_calibrations_mask(3u,x,n,1u,y,n));
 snapshot(100u,200u);denied_both();
 puts("PASS: host-only preflight uses joint pair plus raw tolerance and freshness");
 return 0;
}
