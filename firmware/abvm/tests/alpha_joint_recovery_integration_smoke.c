/* Host-only integration: real experimental Guard + real calibration runtime.
 * Sensors, VM actions and nonvolatile storage are mocks. NOT device firmware. */
#include "guard_runtime.h"
#include "calibration_runtime.h"
#include "arm_uart_mouse.h"
#include "hid_keyboard.h"
#define guard_runtime_active_profile mock_guard_runtime_active_profile
#define guard_runtime_dual_calibration_mask mock_guard_runtime_dual_calibration_mask
#define guard_runtime_dual_sensor_enabled mock_guard_runtime_dual_sensor_enabled
#define guard_runtime_get_profile_independent_calibration mock_guard_runtime_get_profile_independent_calibration
#define guard_runtime_get_profile_pair_calibration mock_guard_runtime_get_profile_pair_calibration
#define guard_runtime_get_profile_photocell2_calibration mock_guard_runtime_get_profile_photocell2_calibration
#define guard_runtime_get_profile_photocell_calibration mock_guard_runtime_get_profile_photocell_calibration
#define guard_runtime_get_profile_range mock_guard_runtime_get_profile_range
#define guard_runtime_independent_axis_matches mock_guard_runtime_independent_axis_matches
#define guard_runtime_independent_calibration_mask mock_guard_runtime_independent_calibration_mask
#define guard_runtime_paused mock_guard_runtime_paused
#define guard_runtime_photocell_enabled mock_guard_runtime_photocell_enabled
#define guard_runtime_profile_matches_pair mock_guard_runtime_profile_matches_pair
#define guard_runtime_profile_matches_photocells mock_guard_runtime_profile_matches_photocells
#define guard_runtime_profile_name mock_guard_runtime_profile_name
#define guard_runtime_profile_pair_calibrated mock_guard_runtime_profile_pair_calibrated
#define guard_runtime_running mock_guard_runtime_running
#define guard_runtime_set_independent_calibrations_mask mock_guard_runtime_set_independent_calibrations_mask
#define guard_runtime_set_profile_pair_calibrations_mask mock_guard_runtime_set_profile_pair_calibrations_mask
#define guard_runtime_set_profile_pair_centers mock_guard_runtime_set_profile_pair_centers
#define guard_runtime_set_profile_pair_centers_batch mock_guard_runtime_set_profile_pair_centers_batch
#define guard_runtime_set_profile_pair_centers_mask mock_guard_runtime_set_profile_pair_centers_mask
#define guard_runtime_set_profile_photocell2_calibrations_mask mock_guard_runtime_set_profile_photocell2_calibrations_mask
#define guard_runtime_set_profile_photocell_centers_mask mock_guard_runtime_set_profile_photocell_centers_mask
#define guard_runtime_set_profile_photocell_pair_calibrations_mask mock_guard_runtime_set_profile_photocell_pair_calibrations_mask
#define guard_runtime_set_profile_photocell_tolerances_mask mock_guard_runtime_set_profile_photocell_tolerances_mask
#define guard_runtime_set_profile_range mock_guard_runtime_set_profile_range
#define guard_runtime_unique_primary_profile mock_guard_runtime_unique_primary_profile
#define guard_runtime_unique_secondary_profile mock_guard_runtime_unique_secondary_profile
#define guard_runtime_validate_independent_calibrations_mask mock_guard_runtime_validate_independent_calibrations_mask
#define guard_runtime_validate_profile_pair_calibration_values_mask mock_guard_runtime_validate_profile_pair_calibration_values_mask
#define guard_runtime_validate_profile_pair_calibrations_mask mock_guard_runtime_validate_profile_pair_calibrations_mask
#define guard_runtime_validate_profile_pair_center mock_guard_runtime_validate_profile_pair_center
#define guard_runtime_validate_profile_pair_centers mock_guard_runtime_validate_profile_pair_centers
#define guard_runtime_validate_profile_pair_centers_mask mock_guard_runtime_validate_profile_pair_centers_mask
bool mock_guard_runtime_validate_profile_pair_calibrations_mask(uint16_t,const uint32_t [9],const uint32_t [9],const int32_t [9],const uint32_t [9]);
bool mock_guard_runtime_set_profile_pair_calibrations_mask(uint16_t,const uint32_t [9],const uint32_t [9],const int32_t [9],const uint32_t [9]);
#define main alpha_legacy_stub_main
#include "light_calibration_runtime_smoke.c"
#undef main
#undef guard_runtime_active_profile
#undef guard_runtime_dual_calibration_mask
#undef guard_runtime_dual_sensor_enabled
#undef guard_runtime_get_profile_independent_calibration
#undef guard_runtime_get_profile_pair_calibration
#undef guard_runtime_get_profile_photocell2_calibration
#undef guard_runtime_get_profile_photocell_calibration
#undef guard_runtime_get_profile_range
#undef guard_runtime_independent_axis_matches
#undef guard_runtime_independent_calibration_mask
#undef guard_runtime_paused
#undef guard_runtime_photocell_enabled
#undef guard_runtime_profile_matches_pair
#undef guard_runtime_profile_matches_photocells
#undef guard_runtime_profile_name
#undef guard_runtime_profile_pair_calibrated
#undef guard_runtime_running
#undef guard_runtime_set_independent_calibrations_mask
#undef guard_runtime_set_profile_pair_calibrations_mask
#undef guard_runtime_set_profile_pair_centers
#undef guard_runtime_set_profile_pair_centers_batch
#undef guard_runtime_set_profile_pair_centers_mask
#undef guard_runtime_set_profile_photocell2_calibrations_mask
#undef guard_runtime_set_profile_photocell_centers_mask
#undef guard_runtime_set_profile_photocell_pair_calibrations_mask
#undef guard_runtime_set_profile_photocell_tolerances_mask
#undef guard_runtime_set_profile_range
#undef guard_runtime_unique_primary_profile
#undef guard_runtime_unique_secondary_profile
#undef guard_runtime_validate_independent_calibrations_mask
#undef guard_runtime_validate_profile_pair_calibration_values_mask
#undef guard_runtime_validate_profile_pair_calibrations_mask
#undef guard_runtime_validate_profile_pair_center
#undef guard_runtime_validate_profile_pair_centers
#undef guard_runtime_validate_profile_pair_centers_mask
#define PROFILE_COUNT 9u
#define PROFILE_SIZE_V8 96u
#define DESCRIPTOR_SIZE (8u+PROFILE_COUNT*PROFILE_SIZE_V8)

static uint8_t descriptor[DESCRIPTOR_SIZE];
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
bool mock_keyboard_busy,mock_mouse_busy,mock_mouse_releasing;
bool hid_keyboard_busy(void) { return mock_keyboard_busy; }
bool arm_uart_mouse_busy(void) { return mock_mouse_busy; }
bool arm_uart_mouse_releasing(void) { return mock_mouse_releasing; }
bool light_sensor_latest(uint32_t *lux,uint32_t *age,uint32_t now) {
    (void)lux;(void)age;(void)now;return false;
}
static AbvmVm vm;
static void setup_real_guard_mask(uint16_t mask) {
    make_descriptor();memset(&vm,0,sizeof(vm));
    alpha_saved_mask1=alpha_saved_mask2=0u;fail_save=false;
    live_pair_available=true;photocell_live_available=false;
    live_pair=(LightSensorSnapshot){.primary_valid=true,.secondary_present=true,
      .secondary_valid=true,.primary_lux_tenths=100u,.secondary_lux_tenths=200u,
      .primary_age_ms=0u,.secondary_age_ms=0u};
    assert(guard_runtime_init(&vm));calibration_runtime_init(NULL);
    uint32_t x[9],y[9],n[9];
    for(unsigned i=0;i<9;i++){x[i]=100u+400u*i;y[i]=200u+400u*i;n[i]=20u;}
    assert(guard_runtime_set_independent_calibrations_mask(mask,x,n,mask,y,n));
    assert(guard_runtime_start(0));
    guard_runtime_observe_pair(&vm,100u,200u,0u);
    guard_runtime_observe_pair(&vm,100u,200u,1u);
    assert(guard_runtime_active_profile()==1u);
    vm.status=ABVM_STATUS_RUNNING;vm.route_id=5u;
    GuardRuntimeEvent e;while(guard_runtime_take_event(&e)){}
}
static void setup_real_guard(void) {setup_real_guard_mask(0x1ffu);}
static void step(uint32_t now) {
    /* main.c services calibration before Guard. */
    calibration_runtime_service(now);guard_runtime_service(&vm,now);
}
static uint32_t center(bool secondary) {
    uint32_t c=0,n=0;bool valid=false;
    assert(guard_runtime_get_profile_independent_calibration(1u,secondary,&c,&n,&valid));
    assert(valid&&n==20u);return c;
}
int main(void) {
    setup_real_guard();
    /* Joint-recognized 4.5 lux drift: no write until 5 continuous seconds. */
    live_pair.primary_lux_tenths=145u;
    for(uint32_t t=1000;t<6000;t+=250){step(t);assert(center(false)==100u);assert(vm.status==ABVM_STATUS_RUNNING);}
    step(6000);assert(center(false)==145u);assert(center(true)==200u);
    assert(alpha_saved_mask1==0u); /* deferred while Guard runs */
    guard_runtime_stop();fail_save=true;calibration_runtime_service(6010u);
    assert(alpha_saved_mask1==0u);
    fail_save=false;calibration_runtime_service(11010u);
    assert(alpha_saved_mask1==1u&&alpha_saved_centers1[0]==145u);
    assert(alpha_saved_tolerances1[0]==20u);
    /* Reload sees the persisted center; only the selected axis was written. */
    assert(guard_runtime_init(&vm));calibration_runtime_init(NULL);
    assert(center(false)==145u&&alpha_saved_mask2==0u);
    /* Mirror axis, still while joint classification uniquely identifies scene. */
    setup_real_guard();live_pair.secondary_lux_tenths=245u;
    for(uint32_t t=1000;t<=6000;t+=250)step(t);
    assert(center(false)==100u&&center(true)==245u&&vm.status==ABVM_STATUS_RUNNING);
    /* Stale input resets the 5-second capture, even if fresh after. */
    setup_real_guard();live_pair.primary_lux_tenths=145u;
    for(uint32_t t=1000;t<=3000;t+=250)step(t);
    live_pair.primary_age_ms=251u;step(3250u);live_pair.primary_age_ms=0u;
    for(uint32_t t=3500;t<8500;t+=250){step(t);assert(center(false)==100u);}
    step(8500);assert(center(false)==145u);
    /* Reusing one still-fresh sensor reading does not complete the window. */
    setup_real_guard();live_pair.primary_lux_tenths=145u;
    for(uint32_t t=1000;t<=5750;t+=250)step(t);
    live_pair.secondary_age_ms=250u;step(6000u);assert(center(false)==100u);
    live_pair.secondary_age_ms=0u;step(6250u);assert(center(false)==145u);
    /* A different known pair interrupts learning, including while a route
     * suppresses normal scene updates. Returning requires a fresh 5 s window. */
    setup_real_guard();live_pair.primary_lux_tenths=145u;
    for(uint32_t t=1000;t<=3000;t+=250)step(t);
    live_pair.primary_lux_tenths=500u;live_pair.secondary_lux_tenths=600u;step(3250);
    live_pair.primary_lux_tenths=145u;live_pair.secondary_lux_tenths=200u;
    for(uint32_t t=3500;t<8500;t+=250){step(t);assert(center(false)==100u);}
    step(8500);assert(center(false)==145u);
    /* No automatic learning with any missing calibration. */
    setup_real_guard_mask(0x0ffu);live_pair.primary_lux_tenths=145u;
    for(uint32_t t=1000;t<=6500;t+=250)step(t);
    assert(center(false)==100u&&alpha_saved_mask1==0u);
    /* Unknown pair must stop at 1 s, not be held for recovery. */
    setup_real_guard();live_pair.primary_lux_tenths=201u;
    step(1000);step(1999);assert(vm.status==ABVM_STATUS_RUNNING);
    step(2000);assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
    assert(center(false)==100u&&alpha_saved_mask1==0u);
    GuardRuntimeEvent e;assert(guard_runtime_take_event(&e));
    assert(e.type==GUARD_EVENT_SENSOR_INTERLOCK&&!strcmp(e.reason,"joint-sensors-unclear"));
    /* Drift in both axes does not authorize an automatic center update. */
    setup_real_guard();live_pair.primary_lux_tenths=145u;live_pair.secondary_lux_tenths=245u;
    for(uint32_t t=1000;t<=6500;t+=250)step(t);
    assert(center(false)==100u&&center(true)==200u);
    puts("PASS: host Guard + calibration recovery integration (mocked sensors/VM/store)");
    return 0;
}
