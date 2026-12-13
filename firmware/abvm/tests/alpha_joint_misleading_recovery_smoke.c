#include "alpha_real_store_fixture_generated.h"

static void test_unrelated_scene_false_learning(void){
 fixture();
 /* The scene is labelled externally as unrelated; the sensor API only sees its readings. */
 live_pair.primary_lux_tenths=145u;
 for(uint32_t t=1000;t<=6000;t+=250)step(t);
 assert(vm.status==ABVM_STATUS_RUNNING && center(false)==145u && stored(false)==100u);
 guard_runtime_stop();calibration_runtime_service(6010);boot();
 assert(center(false)==145u && stored(false)==145u);
 puts("Unrelated scene (14.5,20): learned 10->14.5 lux, saved after stop, reloaded");
}
static void test_cumulative_steps(void){
 fixture();
 const uint32_t targets[]={145u,190u,235u};
 for(unsigned i=0;i<3;i++){
  live_pair.primary_lux_tenths=targets[i];
  for(uint32_t t=1000u+i*6000u;t<=6000u+i*6000u;t+=250u)step(t);
  fprintf(stderr,"Step %u: %.1f lux, status %u\n",i+1,center(false)/10.0,vm.status);
  assert(vm.status==ABVM_STATUS_RUNNING&&center(false)==targets[i]);
  step(6250u+i*6000u); /* fresh centered sample clears recovery latch */
 }
 guard_runtime_stop();calibration_runtime_service(18010u);boot();
 assert(center(false)==235u && stored(false)==235u);
 puts("Three updates: center 10->23.5 lux saved, each step within moving cap");
}
int main(void){
 prior_real_store_main();
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
 test_unrelated_scene_false_learning();test_cumulative_steps();
 free(test_flash);return 0;
}
