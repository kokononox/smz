/* Host-only. Injected anchor; this isolated lab does not exercise the main
 * interlock handler or its persistent start gate. Never flash. */
#include "alpha_real_store_fixture_generated.h"
void alpha_anchor_lab_set(uint8_t profile, bool secondary, uint32_t original);
static void capture(uint32_t value,uint32_t start) {
 live_pair.primary_lux_tenths=value;
 for(uint32_t t=start;t<=start+5000u;t+=250u)step(t);
}
int main(void){
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
 fixture();capture(145u,1000u);assert(center(false)==100u);
 fixture();alpha_anchor_lab_set(1u,false,100u);alpha_anchor_lab_set(1u,true,200u);
 capture(145u,1000u);assert(center(false)==145u);step(6250u);
 capture(190u,7000u);assert(center(false)==190u);step(12250u);
 capture(235u,13000u);assert(center(false)==190u);
 assert(calibration_store_recal_required_mask()&(uint16_t)(1u<<0u));
 assert(vm.status==ABVM_STATUS_RUNNING);
 guard_runtime_stop();calibration_runtime_service(18010u);
 assert(stored(false)==190u);boot();assert(center(false)==190u);
 puts("PASS host recovery/store: missing anchor rejected; +4.5,+9 accepted; +13.5 rejected; +9 saved/reloaded");
 puts("GAP: isolated recovery lab leaves VM running; main-loop start gate not exercised");
 free(test_flash);return 0;
}
