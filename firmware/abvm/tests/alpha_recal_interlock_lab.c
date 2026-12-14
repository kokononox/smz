/* HOST-ONLY lab. The runtime anchor experiment is not device proof; the
 * interlock storage itself is exercised across simulated reloads here. */
#include "alpha_real_store_fixture_generated.h"
static const uint8_t calibration_order[9]={1u,2u,3u,4u,5u,6u,9u,7u,8u};
static void manual_profile(uint8_t profile,bool corrupt) {
 guard_runtime_stop(); vm.status=ABVM_STATUS_STOPPED;
 assert(profile>=1u&&profile<=9u);
 assert(calibration_runtime_blue_long(7000));
 unsigned slot=0u;
 while(calibration_order[slot]!=profile) {
  assert(calibration_runtime_blue_short(7001u+slot));
  char skipped[512];(void)calibration_runtime_take_event(skipped,sizeof(skipped));
  assert(++slot<9u);
 }
 assert(calibration_runtime_yellow_short(7100));
 bad_extension=corrupt; calibration_runtime_service(12001); bad_extension=false;
 char event[512]; assert(calibration_runtime_take_event(event,sizeof(event)));
 assert(strstr(event,corrupt?"ERR|CAL|SAVE|kind=alpha-independent":"alpha=independent"));
 assert(calibration_runtime_blue_long(12002));
}
static uint8_t pending_profile(void) {
 uint16_t mask=calibration_store_recal_required_mask();
 for(uint8_t id=1u;id<=9u;id++)
  if(mask&(uint16_t)(1u<<(id-1u)))return id;
 return 0u;
}
static void manual(bool corrupt) { manual_profile(1u,corrupt); }
static void start(void) {
 live_pair.primary_lux_tenths=100; live_pair.secondary_lux_tenths=200;
 assert(guard_runtime_start(0)); guard_runtime_observe_pair(&vm,100,200,0);
 guard_runtime_observe_pair(&vm,100,200,1); assert(guard_runtime_active_profile()==1);
 vm.status=ABVM_STATUS_RUNNING; vm.route_id=5;
 GuardRuntimeEvent event; while(guard_runtime_take_event(&event)){}
}
static void sample(bool second,uint32_t value,uint32_t start_time) {
 if(second) live_pair.secondary_lux_tenths=value; else live_pair.primary_lux_tenths=value;
 for(uint32_t t=start_time;t<=start_time+5000;t+=250)step(t);
}
static void check_stop(void) {
 assert(vm.status==ABVM_STATUS_STOPPED); assert(!guard_runtime_running());
 GuardRuntimeEvent e; assert(guard_runtime_take_event(&e));
 assert(e.type==GUARD_EVENT_SENSOR_INTERLOCK);
 assert(!strcmp(e.reason,"anchor-recalibration-required"));
 assert(!guard_runtime_start(20000));
 assert(!guard_runtime_start_after_restart(20000));
}
static void test_axis(bool second) {
 fixture(); manual(false); boot(); start();
 uint32_t base=second?200:100;
 sample(second,base+45,1000); assert(center(second)==base+45); step(6250);
 sample(second,base+90,7000); assert(center(second)==base+90); step(12250);
 sample(second,base+135,13000); assert(center(second)==base+90); check_stop();
 assert(calibration_store_recal_required_mask()&&
        (calibration_store_recal_required_mask()&
         (uint16_t)(calibration_store_recal_required_mask()-1u))==0u);
 uint8_t affected=pending_profile();assert(affected);
 assert(calibration_store_recal_required_mask()&
        (uint16_t)(1u<<(affected-1u)));
 uint8_t wrong=affected==9u?1u:(uint8_t)(affected+1u);
 guard_runtime_lab_anchor_recalibrated(wrong); assert(!guard_runtime_start(20000));
 manual_profile(affected,true); assert(!guard_runtime_start(20000));
 assert(calibration_store_recal_required_mask()&
        (uint16_t)(1u<<(affected-1u)));
 manual_profile(affected,false);
 assert(!(calibration_store_recal_required_mask()&
         (uint16_t)(1u<<(affected-1u))));
 live_pair.primary_lux_tenths=100;live_pair.secondary_lux_tenths=200;
 assert(guard_runtime_start(20000));
 printf("%s: fault stops VM; failed calibration blocks, successful matching calibration permits start\n",second?"secondary":"primary");
}
static void test_missing(void) {
 fixture(); sample(false,145,1000); assert(center(false)==100); check_stop();
 manual(true); assert(!guard_runtime_start(20000));
 assert(calibration_store_recal_required_mask()!=0u);
 printf("missing anchor persists a manual-recalibration requirement\n");
}
static void test_reboot_gap(void) {
 fixture(); manual(false); boot(); start();
 sample(false,145,1000); step(6250); sample(false,190,7000); step(12250);
 sample(false,235,13000);check_stop();
 uint16_t pending=calibration_store_recal_required_mask();
 assert(pending&&(pending&(uint16_t)(pending-1u))==0u&&!(pending&(1u<<9u)));
 uint8_t affected=pending_profile();assert(affected);
 boot(); live_pair.primary_lux_tenths=100;live_pair.secondary_lux_tenths=200;
 assert(calibration_store_recal_required_mask()==pending);
 manual_profile(affected,false);
 assert(!(calibration_store_recal_required_mask()&
          (uint16_t)(1u<<(affected-1u))));
 assert(guard_runtime_start(20000));
 printf("PASS reboot: only affected profile remains locked until manual recalibration\n");
}
int main(void) {
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
 test_axis(false);test_axis(true);test_missing();test_reboot_gap();
 free(test_flash);return 0;
}
