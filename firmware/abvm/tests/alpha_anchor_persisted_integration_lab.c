/* Host only: real calibration + Guard + store, mocked sensors/flash/VM. */
#include "alpha_real_store_fixture_generated.h"
static uint32_t anchor(bool second) {
 uint32_t a=0;assert(alpha_anchor_store_get(1,second,&a));return a;
}
static void sample(bool secondary,uint32_t value,uint32_t start) {
 if(secondary)live_pair.secondary_lux_tenths=value;else live_pair.primary_lux_tenths=value;
 for(uint32_t t=start;t<=start+5000u;t+=250u)step(t);
}
static void manual(bool corrupt) {
 guard_runtime_stop();vm.status=ABVM_STATUS_STOPPED;
 assert(calibration_runtime_blue_long(7000));assert(calibration_runtime_yellow_short(7001));
 bad_extension=corrupt;calibration_runtime_service(12001);bad_extension=false;
 char event[512];assert(calibration_runtime_take_event(event,sizeof(event)));
 if(corrupt)assert(strstr(event,"ERR|CAL|SAVE|kind=alpha-independent"));
 else assert(strstr(event,"alpha=independent"));
 assert(calibration_runtime_blue_long(12002));
}
static void start(void) {
 live_pair.primary_lux_tenths=100;live_pair.secondary_lux_tenths=200;
 assert(guard_runtime_start(0));guard_runtime_observe_pair(&vm,100,200,0);
 guard_runtime_observe_pair(&vm,100,200,1);assert(guard_runtime_active_profile()==1);
 vm.status=ABVM_STATUS_RUNNING;vm.route_id=5;
 GuardRuntimeEvent e;while(guard_runtime_take_event(&e)){}
}
static void test_missing_and_failed_manual(void) {
 fixture();uint32_t a;assert(!alpha_anchor_store_get(1,false,&a));
 sample(false,145,1000);assert(center(false)==100);assert(vm.status==ABVM_STATUS_RUNNING);
 manual(true);assert(!alpha_anchor_store_get(1,false,&a));boot();
 assert(!alpha_anchor_store_get(1,false,&a));assert(center(false)==100&&center(true)==200);
 printf("missing anchor rejects update; failed manual save does not fabricate anchor\n");
}
static void test_manual_retry_after_prior_anchor(void) {
 fixture();guard_runtime_stop();
 assert(alpha_anchor_store_manual(1,80,20,180,20));boot();
 assert(center(false)==80&&center(true)==180);
 manual(true);assert(center(false)==80&&center(true)==180);
 assert(anchor(false)==80&&anchor(true)==180);boot();
 assert(center(false)==80&&center(true)==180);
 assert(anchor(false)==80&&anchor(true)==180);
 manual(false);boot();assert(center(false)==100&&center(true)==200);
 assert(anchor(false)==100&&anchor(true)==200);
 printf("failed manual recalibration preserves prior centers/anchors, retry updates both\n");
}
static void test_axis(bool second) {
 fixture();manual(false);assert(anchor(false)==100&&anchor(true)==200);
 boot();assert(anchor(false)==100&&anchor(true)==200);start();
 uint32_t base=second?200:100;
 sample(second,base+45,1000);assert(center(second)==base+45);step(6250);
 sample(second,base+90,7000);assert(center(second)==base+90);step(12250);
 sample(second,base+135,13000);assert(center(second)==base+90);
 assert(vm.status==ABVM_STATUS_RUNNING); /* known missing fail-safe stop */
 guard_runtime_stop();calibration_runtime_service(18010);
 assert(stored(second)==base+90);boot();assert(center(second)==base+90);
 assert(anchor(false)==100&&anchor(true)==200);
 printf("%s axis: manual->reboot->+4.5/+9 accepted->+13.5 rejected->saved/reboot; VM still running\n",second?"secondary":"primary");
}
int main(void) {
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
 test_missing_and_failed_manual();test_manual_retry_after_prior_anchor();test_axis(false);test_axis(true);
 free(test_flash);return 0;
}
