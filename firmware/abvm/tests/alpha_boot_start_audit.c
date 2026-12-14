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



static AbvmVm vm;
static struct {int x;} shift_identity;
static bool sensor_interlock_latched, shift_checkpoint, shift_key_inflight, mirror_native_suspended;
static uint16_t recal_required_mask;
static int cycle_starts, direct_mouse, direct_key, alarm_stops;
#if !ABVM_ALPHA_FIRST_ACTION_RUNTIME_LAB
static bool alpha_first_output_allowed(uint32_t now){
 (void)now;
 return !((ABVM_ALPHA_MODE!=0)&&sensor_interlock_latched);
}
static void alpha_first_output_accepted(void){}
#endif
static void shift_identity_forget(void*x){(void)x;}
static void hid_keyboard_set_shift(int x){(void)x;}
static bool calibration_store_shift_clear(void){return true;}
static uint16_t calibration_store_recal_required_mask(void){return recal_required_mask;}
static bool calibration_runtime_active(void){return false;}
static bool arm_uart_mouse_ready(void){return true;}
static const char* arm_uart_mouse_version(void){return "mock";}
static const char* arm_uart_mouse_fault(void){return "mock";}
bool light_sensor_present(void){return true;}
static bool cycle_runtime_manual_start(uint32_t t){(void)t;cycle_starts++;return true;}
static void release_all_actors(uint32_t t){(void)t;}
static void buzzer_sensor_alarm_stop(void){alarm_stops++;}
#define BUZZER_CUE_START 1
#define GAME_ROUTE_ID 8u
static void buzzer_play(int cue,uint32_t t){(void)cue;(void)t;}
typedef enum {ARM_MOUSE_ACCEPTED, ARM_MOUSE_INVALID} ArmMouseSubmit;
typedef enum {HID_KEYBOARD_ACCEPTED, HID_KEYBOARD_INVALID} HidKeyboardSubmit;
static ArmMouseSubmit arm_uart_mouse_submit_live(const char *cmd,uint32_t now){(void)cmd;(void)now;direct_mouse++;return ARM_MOUSE_ACCEPTED;}
static HidKeyboardSubmit hid_keyboard_submit_live(const char *cmd,uint32_t now){(void)cmd;(void)now;direct_key++;return HID_KEYBOARD_ACCEPTED;}
static int arm_uart_host_usb_state(void){return 1;}
#include "start_control_extracted.inc"
static void direct_control(const char *line,uint32_t now){
#include "direct_control_extracted.inc"
}
static void snapshot(uint32_t a,uint32_t b){
 pair_snapshot=(LightSensorSnapshot){.primary_valid=true,.secondary_present=true,.secondary_valid=true,
 .primary_lux_tenths=a,.secondary_lux_tenths=b,.primary_age_ms=0u,.secondary_age_ms=0u};
}
int main(void) {
 make_descriptor();memset(&vm,0,sizeof(vm));assert(guard_runtime_init(&vm));
 uint32_t x[9]={100u,500u,900u,1300u,1700u,2100u,2500u,2900u,3300u};
 uint32_t y[9]={200u,600u,1000u,1400u,1800u,2200u,2600u,3000u,3400u};
 uint32_t n[9]={20u,20u,20u,20u,20u,20u,20u,20u,20u};
 assert(guard_runtime_set_independent_calibrations_mask(0x1ffu,x,n,0x1ffu,y,n));
 sensor_interlock_latched=true;cycle_starts=direct_mouse=direct_key=alarm_stops=0;
 snapshot(12000u,12100u);
 recal_required_mask=(uint16_t)(1u<<1u);
 start_control(0u,true);
 assert(sensor_interlock_latched&&!guard_runtime_running()&&cycle_starts==0);
 recal_required_mask=0u;
 start_control(0u,false);assert(sensor_interlock_latched&&!guard_runtime_running()&&cycle_starts==0);
 start_control(0u,true);assert(sensor_interlock_latched&&!guard_runtime_running()&&cycle_starts==0&&alarm_stops==0);
 puts("PASS: extracted main start_control + real Guard refuse unknown pair at simulated boot");
 /* Direct host commands must remain blocked while the Alpha interlock is set. */
 direct_control("MMOVE|5,5",0);direct_control("KCOMBO|a",0);
 assert(sensor_interlock_latched&&direct_mouse==0&&direct_key==0);
 puts("PASS: live mouse and keyboard commands are blocked by sensor interlock");
 /* Simulate only Guard memory update, NOT the manual capture/save transaction. */
 x[0]=12000u;y[0]=12100u;assert(guard_runtime_set_independent_calibrations_mask(1u,x,n,1u,y,n));
 uint32_t c,t;bool valid;
 assert(guard_runtime_get_profile_independent_calibration(2u,false,&c,&t,&valid)&&valid&&c==500u);
 start_control(1u,true);assert(!sensor_interlock_latched&&guard_runtime_running()&&cycle_starts==1);
 direct_control("MMOVE|5,5",1);direct_control("KCOMBO|a",1);
 assert(direct_mouse==1&&direct_key==1);
 puts("PASS: direct commands remain available after manual start");
 puts("PASS: after simulated profile-1 calibration update, manual start accepted; profile 2 unchanged");
 /* Input can change after start but before the first VM action. */
 snapshot(99999u,99999u);guard_runtime_service(&vm,2u);guard_runtime_service(&vm,1002u);
 assert(guard_runtime_running());
 puts("GAP: stopped mock VM leaves Guard running after input becomes unknown");
 return 0;
}
